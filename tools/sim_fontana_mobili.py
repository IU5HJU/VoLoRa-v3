#!/usr/bin/env python3
"""Studio (30/11/2026): conviene la fontana (tools/fontana.py) fra stazioni mobili e fra nodi isofrequenza e mobili, rispetto alla ritrasmissione selettiva con STATUS?
Modello a livello di frame, STUDIO sul PC, nessuna misura: ogni frame DATA porta un simbolo da `chunk` byte (240 byte ai gradini veloci, 64 a R10); l'oggetto e' diviso in generazioni da
al massimo G simboli (la decodifica e' un'eliminazione di Gauss sui bit: su ESP32 non si puo' fare su migliaia di simboli); ogni ricevitore perde i frame in modo indipendente (probabilita' p_i).
Tre schemi, stesso canale, tempo = frame inviati x tempo del frame + giri di STATUS a slot (N slot da 24 byte + guardia):
  selettiva : finestre di 16 frame, STATUS a slot di tutti, si rimanda l'UNIONE dei simboli mancanti (come il gruppo di oggi);
  fontana   : prima i simboli sorgente (sistematica), poi giri di riparazione: ogni ricevitore dice di quanti simboli ha ancora bisogno per generazione, si manda il massimo;
  carosello : fontana senza ritorno: sorgente + eps*K simboli di riparazione, nessun STATUS; riesce o no (si misura la probabilita' per ogni eps).
Uso:  python3 tools/sim_fontana_mobili.py"""
import math
import os
import random
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fontana  # noqa: E402
import protocollo_immagini as pi  # noqa: E402

GUARD = 0.15
WINDOW = 16


def params(rung, size):
    chunk = pi.chunk_size(rung)
    return dict(rung=rung, chunk=chunk, K=math.ceil(size / chunk), t_f=pi.frame_airtime_s(rung, chunk + pi.DATA_HEADER), t_s=pi.frame_airtime_s(rung, 24) + GUARD)


def gens(K, G):
    out, i = [], 0
    while i < K:
        g = min(G, K - i)
        out.append((i, g))
        i += g
    return out


class Rx:
    def __init__(self, gl):
        self.rows = [dict() for _ in gl]        # per generazione: bit piu' alto -> maschera (base della matrice a scalini su GF(2))

    def add(self, gi, mask):
        rows = self.rows[gi]
        while mask:
            p = mask.bit_length() - 1
            if p in rows:
                mask ^= rows[p]
            else:
                rows[p] = mask
                return
        return

    def rank(self, gi):
        return len(self.rows[gi])


def esi_mask(obj, gi, esi, g):
    return fontana.sottoinsieme((obj << 8) ^ gi, esi, g, True)


def selettiva(P, loss, G, rng):
    """Finestre di WINDOW frame; STATUS a slot; si rimanda l'unione dei mancanti. I simboli sono i sorgente (nessun codice)."""
    K, n = P["K"], len(loss)
    have = [[False] * K for _ in loss]
    t, frames = 0.0, 0
    while True:
        need = [k for k in range(K) if not all(h[k] for h in have)]
        if not need:
            return t, frames
        todo = need[:WINDOW]
        for k in todo:
            for i, p in enumerate(loss):
                if rng.random() >= p:
                    have[i][k] = True
        t += len(todo) * P["t_f"] + GUARD + n * P["t_s"] + GUARD
        frames += len(todo)
        if t > 20 * 3600:
            return t, frames


def fontana_fb(P, loss, G, rng):
    """Sistematica poi giri di riparazione con STATUS a slot (una sola riga per generazione e ricevitore: quanto manca)."""
    K, n = P["K"], len(loss)
    gl = gens(K, G)
    rx = [Rx(gl) for _ in loss]
    nxt = [0] * len(gl)
    t, frames = 0.0, 0
    first = True
    while True:
        batch = []
        if first:
            for gi, (_, g) in enumerate(gl):
                batch += [(gi, e) for e in range(g)]
                nxt[gi] = g
            first = False
        else:
            for gi, (_, g) in enumerate(gl):
                d = max(g - r.rank(gi) for r in rx)
                batch += [(gi, nxt[gi] + j) for j in range(d)]
                nxt[gi] += d
        if not batch:
            return t, frames
        for gi, e in batch:
            m = esi_mask(7, gi, e, gl[gi][1])
            for i, p in enumerate(loss):
                if rng.random() >= p:
                    rx[i].add(gi, m)
        frames += len(batch)
        # i giri lunghi si spezzano in finestre da WINDOW frame con STATUS ogni volta (come la selettiva): costo dei giri di ritorno
        windows = math.ceil(len(batch) / WINDOW)
        t += len(batch) * P["t_f"] + windows * (GUARD + n * P["t_s"] + GUARD)
        if t > 20 * 3600:
            return t, frames


def carosello(P, loss, G, eps, rng):
    """Senza ritorno: K sorgente + ceil(eps*K) di riparazione ripartiti sulle generazioni. True se tutti decodificano."""
    K = P["K"]
    gl = gens(K, G)
    rx = [Rx(gl) for _ in loss]
    total = 0
    for gi, (_, g) in enumerate(gl):
        extra = math.ceil(eps * g)
        for e in range(g + extra):
            m = esi_mask(7, gi, e, g)
            for i, p in enumerate(loss):
                if rng.random() >= p:
                    rx[i].add(gi, m)
        total += g + extra
    ok = all(all(r.rank(gi) == gl[gi][1] for gi in range(len(gl))) for r in rx)
    return ok, total * P["t_f"], total


def selettiva_multi(P, loss, T, rng):
    """T trasmettitori NON coordinati (per esempio due nodi isofrequenza che si alternano a turni): ognuno vede lo stesso STATUS e sceglie a caso fra i simboli mancanti
    (nessuno sa cosa manda l'altro): ci sono doppioni. Finestre da WINDOW frame in tutto, divise fra i T."""
    K, n = P["K"], len(loss)
    have = [[False] * K for _ in loss]
    t, frames = 0.0, 0
    while True:
        need = [k for k in range(K) if not all(h[k] for h in have)]
        if not need:
            return t, frames
        sent = []
        for _ in range(T):
            sent += [rng.choice(need) for _ in range(max(1, WINDOW // T))]
        for k in sent:
            for i, p in enumerate(loss):
                if rng.random() >= p:
                    have[i][k] = True
        t += len(sent) * P["t_f"] + GUARD + n * P["t_s"] + GUARD
        frames += len(sent)
        if t > 20 * 3600:
            return t, frames


def fontana_multi(P, loss, T, G, rng):
    """T trasmettitori non coordinati con la fontana: ESI = contatore x T + indice del trasmettitore, quindi i simboli dei T trasmettitori sono sempre diversi e
    il flusso complessivo e' esattamente quello di un trasmettitore solo (nessun doppione, nessuna coordinazione sul contenuto): stesso modello di fontana_fb."""
    return fontana_fb(P, loss, G, rng)


def run(rung, size, loss, G, trials, seed=1):
    P = params(rung, size)
    rng = random.Random(seed)
    s = [selettiva(P, loss, G, rng) for _ in range(trials)]
    f = [fontana_fb(P, loss, G, rng) for _ in range(trials)]
    return P, statistics.mean(x[0] for x in s), statistics.mean(x[1] for x in s), statistics.mean(x[0] for x in f), statistics.mean(x[1] for x in f)


def main():
    size, trials = 5000, 40
    print("Fontana contro ritrasmissione selettiva (oggetto %d B, generazioni da 32 simboli, %d prove). Tempo = frame + STATUS a slot di tutti i ricevitori.\n" % (size, trials))
    for rung in (6, 10):
        P = params(rung, size)
        print("gradino R%d: %d simboli da %d B, frame %.2f s, slot di STATUS %.2f s" % (rung, P["K"], P["chunk"], P["t_f"], P["t_s"]))
        print("%-46s %12s %12s %9s | %9s %9s" % ("caso (perdite dei ricevitori)", "selettiva", "fontana", "rapporto", "frame sel", "frame fon"))
        for name, loss in (("1 ricevitore, 10%", [0.1]), ("1 ricevitore, 30%", [0.3]), ("2 ricevitori, 10% e 30%", [0.1, 0.3]), ("4 ricevitori, 10-30%", [0.1, 0.15, 0.2, 0.3]),
                           ("4 ricevitori, 5-50%", [0.05, 0.15, 0.3, 0.5]), ("8 ricevitori, 10-30%", [0.1, 0.12, 0.15, 0.18, 0.2, 0.23, 0.26, 0.3])):
            P, ts, fs, tf, ff = run(rung, size, loss, 32, trials)
            print("%-46s %12s %12s %9.2f | %9.0f %9.0f" % (name, pi.fmt_time(ts), pi.fmt_time(tf), tf / ts, fs, ff))
        print()
    print("Due trasmettitori non coordinati (due nodi isofrequenza che si alternano) verso 4 ricevitori con perdite 10-30%, R10 (tempo e frame):")
    P = params(10, size)
    rng = random.Random(5)
    loss = [0.1, 0.15, 0.2, 0.3]
    ts = [selettiva_multi(P, loss, 2, rng) for _ in range(trials)]
    tu = [selettiva(P, loss, 32, rng) for _ in range(trials)]
    tf = [fontana_multi(P, loss, 2, 32, rng) for _ in range(trials)]
    print("  selettiva, 1 trasmettitore            %9s  %4.0f frame" % (pi.fmt_time(statistics.mean(x[0] for x in tu)), statistics.mean(x[1] for x in tu)))
    print("  selettiva, 2 NON coordinati (a caso)  %9s  %4.0f frame" % (pi.fmt_time(statistics.mean(x[0] for x in ts)), statistics.mean(x[1] for x in ts)))
    print("  fontana,   2 NON coordinati (ESI)     %9s  %4.0f frame" % (pi.fmt_time(statistics.mean(x[0] for x in tf)), statistics.mean(x[1] for x in tf)))
    print()
    print("Carosello senza ritorno (nessuno STATUS): probabilita' che TUTTI i ricevitori decodifichino, per riparazione eps = 0,1 K ... 1,0 K (R6, 4 ricevitori 10-30%, 200 prove)")
    P = params(6, size)
    rng = random.Random(3)
    loss = [0.1, 0.15, 0.2, 0.3]
    for eps in (0.1, 0.25, 0.5, 0.75, 1.0):
        okc = 0
        for _ in range(200):
            ok, t, fr = carosello(P, loss, 32, eps, rng)
            okc += ok
        print("  eps %.2f: %5.1f %% di riuscita, %3d frame (%s)" % (eps, okc / 2.0, fr, pi.fmt_time(t)))
    print()


if __name__ == "__main__":
    main()
