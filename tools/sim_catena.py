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


LORA_RUNGS = [r for r in range(len(pi.RUNGS)) if pi.RUNGS[r][1] == "LORA" and r not in (3, 12, 13, 14)]      # senza R3 (SF6) e senza i gradini che chiedono il TCXO


def margin_pos(xi, xj, m1, d0, rung):
    """Margine in dB al gradino `rung` fra due stazioni a distanza |xi - xj| (stessa unita' di d0); m1 e' il margine a R9 a distanza d0."""
    return m1 + pi.sensitivity_dbm(9) - pi.sensitivity_dbm(rung) - 10 * N_EXP * math.log10(max(abs(xi - xj), 1e-6) / d0)


def scegli_gradino(positions, absent, m1, d0, margin_min=3.0):
    """Il gradino piu' veloce a cui la coppia di stazioni PRESENTI vicine piu' lontana ha almeno margin_min dB (misura dei collegamenti); None se nessuno."""
    pres = [x for k, x in enumerate(positions) if k not in absent]
    dmax = max(b - a for a, b in zip(pres, pres[1:])) if len(pres) > 1 else 0.0
    ordered = sorted(LORA_RUNGS, key=lambda r: pi.net_rate_bps(r), reverse=True)
    for r in ordered:
        if margin_pos(0.0, dmax, m1, d0, r) >= margin_min:
            return r
    return None


def pipeline(n_st, m1, size, seed, F=3, ack=True, repeat=1, max_slots=20000, capture=CAPTURE_DB, positions=None, absent=(), rung=None, guard=0.0, per_rango=False, store_forward=False):
    """Turni con riuso F. positions: ascisse delle stazioni (di base a passo 1), absent: indici delle stazioni assenti, rung: gradino (di base R9), guard: tempo di guardia per slot
    (assorbe l'errore dell'orologio). store_forward: ogni stazione aspetta di avere TUTTO l'oggetto prima di rilanciare (per separare l'effetto della sovrapposizione da quello dei turni e dell'ACK implicito). Completa quando TUTTE le stazioni presenti hanno l'oggetto. Ritorna (tempo, frame trasmessi) o (None, frame)."""
    rng = random.Random(seed)
    rung = RUNG if rung is None else rung
    xs = list(positions) if positions is not None else [float(i) for i in range(n_st)]
    d0 = (xs[-1] - xs[0]) / (n_st - 1) if n_st > 1 else 1.0
    present = [i for i in range(n_st) if i not in absent]
    last = present[-1]
    classe = {i: (k if per_rango else i) % F for k, i in enumerate(present)}      # turno di ogni stazione: dal numero di installazione, o dalla posizione fra le stazioni presenti
    chunk = pi.chunk_size(rung)
    K = math.ceil(size / chunk)
    tf = pi.frame_airtime_s(rung, chunk + pi.DATA_HEADER)
    has = [set() for _ in range(n_st)]
    has[present[0]] = set(range(K))
    acked = [set() for _ in range(n_st)]               # acked[i]: pezzi che la stazione i ha sentito rilanciare da una stazione a valle
    sent = [dict() for _ in range(n_st)]
    queue = [[] for _ in range(n_st)]
    frames = 0
    for s in range(max_slots):
        c = s % F
        tx = {}
        for i in present:
            if classe[i] != c:
                continue
            if i == last:
                if ack and has[i]:
                    tx[i] = ("ack", frozenset(has[i]))
                continue
            if ack:
                if store_forward and i != present[0] and len(has[i]) < K:
                    continue                                # senza sovrapposizione: la stazione rilancia solo quando ha tutto l'oggetto
                pend = [p for p in has[i] if p not in acked[i]]
                if pend:
                    p = min(pend, key=lambda q: (sent[i].get(q, 0), q))
                    tx[i] = ("data", p)
                    sent[i][p] = sent[i].get(p, 0) + 1
            else:
                if i == present[0] and not queue[i] and not sent[i].get("done"):
                    queue[i] = [p for p in range(K) for _ in range(repeat)]
                    sent[i]["done"] = 1
                if queue[i]:
                    tx[i] = ("data", queue[i].pop(0))
        frames += len(tx)
        for j in present:
            if j in tx:
                continue
            heard = []
            for i, fr in tx.items():
                m = margin_pos(xs[i], xs[j], m1, d0, rung) + rng.gauss(0, FADE_DB)
                if m > -3.0:
                    heard.append((m, i, fr))
            if not heard:
                continue
            heard.sort(reverse=True)
            if len(heard) > 1 and heard[0][0] - heard[1][0] < capture:
                continue
            m, i, fr = heard[0]
            if rng.random() >= p_ok(m, chunk + pi.DATA_HEADER):
                continue
            if fr[0] == "data":
                p = fr[1]
                if j > i and p not in has[j]:
                    has[j].add(p)
                    if not ack:
                        for _ in range(repeat):
                            queue[j].append(p)
                if j < i and ack:
                    acked[j].add(p)                         # sento una stazione a valle rilanciare il pezzo: l'ha ricevuto
            elif j < i:
                acked[j].update(fr[1])
        if all(len(has[k]) == K for k in present):
            return (s + 1) * (tf + guard) + (len(present) - 1) * HS_FRAMES * (pi.frame_airtime_s(rung, 30) + 0.15), frames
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


def scenari(size=5000, trials=40, n=8, m1=3.0):
    """Linea piu' realistica: distanze irregolari, stazioni assenti (buchi), errore dell'orologio (assorbito da un tempo di guardia nello slot)."""
    print("Linea di %d stazioni, margine nominale fra vicine %.1f dB a R9, oggetto %d B, %d prove: completa quando TUTTE le stazioni presenti hanno l'oggetto.\n" % (n, m1, size, trials))
    rng = random.Random(11)
    print("%-44s %-24s %-24s %-24s" % ("caso", "R9 fisso, turni dal numero", "gradino misurato, turni dal n.", "gradino misurato, turni per rango"))

    def run(positions_fn, absent_fn, label):
        cells = []
        for fixed, rango in ((True, False), (False, False), (False, True)):
            res, rungs = [], []
            for sd in range(trials):
                pos = positions_fn(random.Random(sd))
                ab = absent_fn(random.Random(sd + 500))
                d0 = (pos[-1] - pos[0]) / (n - 1)
                r = None if fixed else scegli_gradino(pos, ab, m1, d0)
                rungs.append(r)
                if r is None and not fixed:
                    res.append((None, 0))
                    continue
                res.append(pipeline(n, m1, size, sd + 1, positions=pos, absent=ab, rung=r, per_rango=rango))
            ok = [x[0] for x in res if x[0] is not None]
            rr = [x for x in rungs if x is not None]
            cells.append("%3.0f %% %9s%s" % (100.0 * len(ok) / trials, pi.fmt_time(statistics.median(ok)) if ok else "-", (" (R%d)" % statistics.median(rr)) if rr and not fixed else ""))
        print("%-44s %-24s %-24s %-24s" % (label, cells[0], cells[1], cells[2]))

    run(lambda r: [float(i) for i in range(n)], lambda r: (), "regolare")
    def irregolare(r):
        x, out = 0.0, [0.0]
        for _ in range(n - 1):
            x += r.uniform(0.6, 1.4)
            out.append(x)
        return out
    run(irregolare, lambda r: (), "distanze irregolari (60-140 % del passo)")
    run(lambda r: [float(i) for i in range(n)], lambda r: (r.randrange(1, n - 1),), "un buco (stazione assente) a caso")
    def due(r):
        a = r.randrange(1, n - 4)
        return (a, a + 3)
    run(lambda r: [float(i) for i in range(n)], due, "due buchi separati")
    run(irregolare, lambda r: (r.randrange(1, n - 1),), "irregolare e con un buco")
    print()
    print("Errore dell'orologio: ogni stazione ha uno scarto fisso (sigma); lo slot dura tf + guardia, guardia = 4 sigma per non sovrapporre i turni (regolare, R9):")
    print("  %-14s %s" % ("sigma", "tempo mediano (guardia)"))
    for sg in (0.0, 0.05, 0.25, 0.5, 1.0, 2.0):
        g = 4 * sg
        res = [pipeline(n, m1, size, sd + 1, guard=g)[0] for sd in range(trials)]
        ok = [x for x in res if x is not None]
        print("  %-14s %s (guardia %.2f s)" % ("%.2f s" % sg, pi.fmt_time(statistics.median(ok)), g))
    print()


if __name__ == "__main__":
    import sys as _sys
    if "--realistico" in _sys.argv:
        scenari()
    else:
        table()
