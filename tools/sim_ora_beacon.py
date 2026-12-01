#!/usr/bin/env python3
"""Ora dai BEACON su una linea di stazioni (02/12/2026): la stazione 0 ha un GPS con PPS (5 ms); ogni stazione con un'ora abbastanza buona la mette nei suoi BEACON (uno ogni 30 s circa);
chi sente adotta se l'incertezza e' minore. Ogni stazione ha il suo quarzo (deriva casuale entro +-20 ppm); partenza e rilevamento del frame hanno un errore casuale (+-3 ms ciascuno).
Misura quanto l'errore vero resta dentro l'incertezza dichiarata e quanto vale l'incertezza a ogni salto. STUDIO: nessuna misura su schede."""
import os
import random
import statistics
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import beacon_time as bt  # noqa: E402
import frame_mesh as fm  # noqa: E402
import protocollo_immagini as pi  # noqa: E402

T0_UTC_MS = 1796134800000          # istante vero di partenza (arbitrario)
BEACON_S = 30.0
JIT_MS = 3.0                       # errore di partenza e di rilevamento del frame (uniforme +-)


class Station:
    def __init__(self, idx, rng):
        self.idx = idx
        self.ppm = rng.uniform(-DRIFT, DRIFT)
        self.off = rng.uniform(0, 1e6)             # il millis() locale parte da un valore qualunque
        self.clk = bt.Clock()
        self.next_tx = rng.uniform(0, BEACON_S)

    def local_ms(self, true_s):
        return int(round(true_s * 1000.0 * (1 + self.ppm * 1e-6) + self.off))


DRIFT = 20.0


def run(n=6, hours=1.0, loss=0.1, seed=1, rung=10, hop_ms=None, jit_ms=JIT_MS, gps_until=None):
    rng = random.Random(seed)
    if hop_ms is not None:
        bt.HOP_MS = hop_ms
    st = [Station(i, rng) for i in range(n)]
    st[0].clk.set(T0_UTC_MS, bt.SRC_BOARD_GPS, 5, st[0].local_ms(0.0))            # GPS con PPS: ora giusta in partenza
    air_ms = pi.frame_airtime_s(rung, 16) * 1000.0
    t, end = 0.0, hours * 3600.0
    samples = {i: [] for i in range(n)}
    nexts = 60.0
    while t < end:
        tx = min(st, key=lambda s: s.next_tx)
        t = tx.next_tx
        if gps_until is None or t < gps_until:                       # il GPS con PPS rinnova l'ora ogni secondo: qui a ogni evento
            st[0].clk.set(int(T0_UTC_MS + t * 1000.0), bt.SRC_BOARD_GPS, 5, st[0].local_ms(t))
        tx.next_tx += BEACON_S + rng.uniform(-3, 3)
        now_l = tx.local_ms(t)
        info = bt.beacon_time(tx.clk, now_l)
        if info is not None:
            # il BEACON parte con un errore sull'istante: l'ora scritta e' quella letta sull'orologio, il frame parte jit_ms dopo (o prima)
            utc, sg, hp = info
            raw = fm.enc_beacon("IU5H%02d" % tx.idx if False else "IU5HJU", utc, sg, hp)
            d = fm.decode(raw)
            e_tx = rng.uniform(-jit_ms, jit_ms)
            for nb in (tx.idx - 1, tx.idx + 1):
                if 0 <= nb < n and rng.random() >= loss:
                    rx = st[nb]
                    e_rx = rng.uniform(-jit_ms, jit_ms)
                    # il frame e' partito in realta' a t + e_tx e il ricevitore lo rileva a t + air + e_rx: l'ora scritta e' vecchia/nuova di e_tx e il fine frame e' mal letto di e_rx
                    t_rx_true = t + (e_tx + air_ms + e_rx) / 1000.0
                    bt.on_beacon(rx.clk, d, air_ms, rx.local_ms(t_rx_true))
        while nexts < t:
            for s in st:
                if s.clk.valid:
                    now_l = s.local_ms(nexts)
                    err = s.clk.utc_ms(now_l) - (T0_UTC_MS + nexts * 1000.0)
                    samples[s.idx].append((abs(err), s.clk.sigma_now(now_l), s.clk.hops))
            nexts += 60.0
    return samples


if __name__ == "__main__":
    n = 6
    print("Ora dai BEACON, linea di %d stazioni (la 0 ha il GPS con PPS), 1 ora, perdita 10 %%, quarzi +-%g ppm, errore di partenza e rilevamento +-%g ms" % (n, DRIFT, JIT_MS))
    allv = {i: [] for i in range(n)}
    for seed in range(1, 11):
        for i, v in run(n, 1.0, 0.1, seed).items():
            allv[i].extend(v)
    gps_lost = {i: [] for i in range(n)}
    for seed in range(1, 11):
        for i, v in run(n, 1.0, 0.1, seed, gps_until=1200.0).items():
            gps_lost[i].extend(x for x in v)
    print("%-9s %-12s %-18s %-20s %s" % ("stazione", "campioni", "incertezza mediana", "errore massimo", "errore oltre l'incertezza"))
    for i in range(n):
        v = allv[i]
        if not v:
            print("%-9d senza ora" % i)
            continue
        print("%-9d %-12d %-18s %-20s %d" % (i, len(v), "%.0f ms" % statistics.median(x[1] for x in v), "%.1f ms" % max(x[0] for x in v), sum(1 for x in v if x[0] > x[1])))
    print("\nIl GPS della stazione 0 si spegne dopo 20 minuti: errore e incertezza al minuto 60 (la catena si tiene l'ora, l'incertezza cresce con la deriva)")
    for i in range(n):
        v = gps_lost[i][-10:] if gps_lost[i] else []
        if v:
            print("%-9d incertezza %.0f ms, errore massimo %.1f ms" % (i, statistics.median(x[1] for x in v), max(x[0] for x in v)))
