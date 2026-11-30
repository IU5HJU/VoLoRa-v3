#!/usr/bin/env python3
"""Studio (30/11/2026): oggetto trasmesso lungo una LINEA RETTA di stazioni periferiche (emergenza: nessun nodo in altura, solo mobili lungo una tratta).
Tutte sulla stessa frequenza; ognuna sente le vicine (e un po' le seconde e le terze, piu' deboli). Il mittente e' la stazione 0, l'oggetto deve arrivare alla N-1.
Tre schemi, stesso canale a livello di slot (un frame per slot):
  salto-salto : come oggi, punto-punto con selettiva (sim_immagini.Simulator) fra stazioni vicine, una dopo l'altra, ognuna riceve tutto prima di rimandarlo;
  pipeline    : TURNI dall'orologio con riuso dei turni ogni F stazioni (F = 3 di base: la stazione i parla negli slot con slot mod F == i mod F); ogni stazione rilancia subito
                i pezzi che ha sentito (passa da RX a TX nello slot successivo); l'ACK e' IMPLICITO (la stazione i sente la i+1 rilanciare il pezzo); l'ultima manda un frame
                di conferma con la mappa dei pezzi; si rimanda il pezzo meno spedito fra quelli non confermati;
  inondazione : come la pipeline ma senza conferme: ogni stazione rilancia ogni pezzo sentito R volte.
Capture (6 dB) quando due stazioni dello stesso turno si sentono insieme. STUDIO: perdite non calibrate, nessuna misura, setup del collegamento (HELLO e OFFER per salto) incluso
come costo fisso. Uso: python3 tools/sim_catena.py"""
import math
import os
import random
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import protocollo_immagini as pi  # noqa: E402
import sim_immagini as sim  # noqa: E402

N_EXP = 3.5           # esponente di perdita
FADE_DB = 1.5
CAPTURE_DB = 6.0
RUNG = 9              # gradino comune della pipeline (LoRa 125 kHz SF10)
HS_FRAMES = 4         # HELLO, risposta, OFFER, ACCEPT: costo fisso di avviamento di ogni salto


def p_ok(margin_db, nbytes):
    return (1.0 / (1.0 + math.exp(-margin_db / 0.8))) ** (max(nbytes, 1) / 64.0)


def margin_between(i, j, m1):
    """Margine in dB fra due stazioni: m1 e' il margine fra vicine (distanza 1); piu' lontane perdono 10 * n * log10(distanza)."""
    return m1 - 10 * N_EXP * math.log10(abs(i - j))


def salto_salto(n_st, m1, size, seed):
    """Somma dei tempi punto-punto (selettiva, con negoziazione del gradino) per i n_st-1 salti; None se un salto fallisce. prx = sensibilita' del gradino comune + margine."""
    tot = 0.0
    for h in range(n_st - 1):
        ch = sim.Channel(pi.sensitivity_dbm(RUNG) + m1, "costante", rng=random.Random(seed * 100 + h))
        r = sim.Simulator(size, (1 / 3, 2 / 3, 1.0), ch, "SX1278", "SX1278", 3600.0, seed * 100 + h).run()
        if not (r.ok and r.layers_delivered == 3):
            return None
        tot += r.time_s
    return tot


def pipeline(n_st, m1, size, seed, F=3, ack=True, repeat=1, max_slots=20000, capture=CAPTURE_DB):
    """Turni con riuso F. Ritorna (tempo, frame trasmessi) o (None, frame) se non completa entro max_slots."""
    rng = random.Random(seed)
    chunk = pi.chunk_size(RUNG)
    K = math.ceil(size / chunk)
    tf = pi.frame_airtime_s(RUNG, chunk + pi.DATA_HEADER)
    has = [set() for _ in range(n_st)]
    has[0] = set(range(K))
    acked = [set() for _ in range(n_st)]               # acked[i]: pezzi che la stazione i sa gia' arrivati alla i+1
    sent = [dict() for _ in range(n_st)]               # sent[i][p]: quante volte i ha spedito p
    queue = [[] for _ in range(n_st)]                  # inondazione: coda dei pezzi da rilanciare (con le ripetizioni)
    frames = 0
    for s in range(max_slots):
        c = s % F
        tx = {}
        for i in range(n_st):
            if i % F != c:
                continue
            if i == n_st - 1:
                if ack and has[i]:
                    tx[i] = ("ack", frozenset(has[i]))              # la ultima manda la mappa dei pezzi
                continue
            if ack:
                pend = [p for p in has[i] if p not in acked[i]]
                if pend:
                    p = min(pend, key=lambda q: (sent[i].get(q, 0), q))
                    tx[i] = ("data", p)
                    sent[i][p] = sent[i].get(p, 0) + 1
            else:
                if i == 0 and not queue[0] and not sent[0].get("done"):
                    queue[0] = [p for p in range(K) for _ in range(repeat)]
                    sent[0]["done"] = 1
                if queue[i]:
                    tx[i] = ("data", queue[i].pop(0))
        frames += len(tx)
        for j in range(n_st):
            if j in tx:                                     # mezzo duplex: chi trasmette non riceve
                continue
            heard = []
            for i, fr in tx.items():
                m = margin_between(i, j, m1) + rng.gauss(0, FADE_DB)
                if m > -3.0:
                    heard.append((m, i, fr))
            if not heard:
                continue
            heard.sort(reverse=True)
            if len(heard) > 1 and heard[0][0] - heard[1][0] < capture:
                continue                                    # sovrapposizione senza cattura
            m, i, fr = heard[0]
            if rng.random() >= p_ok(m, chunk + pi.DATA_HEADER):
                continue
            if fr[0] == "data":
                p = fr[1]
                if j > i and p not in has[j]:               # una stazione a valle tiene i pezzi sentiti da una qualunque stazione a monte (anche da due salti)
                    has[j].add(p)
                    if not ack:
                        for _ in range(repeat):
                            queue[j].append(p)
                if j == i - 1 and ack:
                    acked[j].add(p)                         # sento la i+1 rilanciare un pezzo: l'ha ricevuto
            elif j == i - 1:
                acked[j].update(fr[1])
        if len(has[n_st - 1]) == K:
            return (s + 1) * tf + (n_st - 1) * HS_FRAMES * (pi.frame_airtime_s(RUNG, 30) + 0.15), frames
    return None, frames


def table(size=5000, trials=40):
    print("Linea di stazioni sulla stessa frequenza: oggetto %d B, R%d (frame %.2f s), %d prove per caso. Tempo fino all'ULTIMA stazione.\n" % (size, RUNG, pi.frame_airtime_s(RUNG, pi.chunk_size(RUNG) + pi.DATA_HEADER), trials))
    for m1 in (6.0, 3.0, 1.5):
        print("margine fra stazioni vicine %.1f dB (perdita di un frame circa %d %%)" % (m1, round(100 * (1 - p_ok(m1, 240 + 6)))))
        print("  %-9s %-34s %-34s %-34s" % ("stazioni", "salto-salto (selettiva)", "pipeline a turni (riuso 3)", "inondazione (3 ripetizioni)"))
        for n in (3, 4, 6, 8):
            cells = []
            ss = [salto_salto(n, m1, size, sd + 1) for sd in range(min(trials, 12))]
            pp = [pipeline(n, m1, size, sd + 1) for sd in range(trials)]
            fl = [pipeline(n, m1, size, sd + 1, ack=False, repeat=3) for sd in range(trials)]
            for res in (ss, pp, fl):
                ok = [r for r in res if (r if not isinstance(r, tuple) else r[0]) is not None]
                t = [r if not isinstance(r, tuple) else r[0] for r in ok]
                fr = [r[1] for r in ok] if res and isinstance(res[0], tuple) else []
                cells.append("%3.0f %% %9s%s" % (100.0 * len(ok) / len(res), pi.fmt_time(statistics.median(t)) if t else "-", ("  %5.0f frame" % statistics.mean(fr)) if fr else ""))
            print("  %-9d %-34s %-34s %-34s" % (n, cells[0], cells[1], cells[2]))
        print()


if __name__ == "__main__":
    table()
