#!/usr/bin/env python3
"""Linea di stazioni (tools/sim_catena.py): python3 -I tests/sim/test_catena.py"""
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import sim_catena as c  # noqa: E402

fails = 0


def check(cond, m):
    global fails
    print(("ok: " if cond else "FALLITO: ") + m)
    if not cond:
        fails += 1


check(c.pipeline(6, 3.0, 5000, 4) == c.pipeline(6, 3.0, 5000, 4), "stesso seme, stesso risultato")
check(c.margin_between(0, 1, 6.0) == 6.0 and abs(c.margin_between(0, 2, 6.0) - (6.0 - 10.5)) < 0.1, "margine fra stazioni: 10,5 dB in meno al raddoppio della distanza")
check(c.p_ok(6.0, 246) > 0.99 and c.p_ok(0.0, 246) < 0.6, "probabilita' del frame: oltre 99 % a 6 dB, sotto il 60 % a 0 dB")

# due stazioni: la pipeline non ha vantaggi ma arriva
t2 = c.pipeline(2, 6.0, 2000, 1)
check(t2[0] is not None, "due stazioni: la pipeline arriva (%.0f s)" % t2[0])

# riuso dei turni: con F = 2 le vicine si sovrappongono e non si completa; con F = 3 si completa
r2 = [c.pipeline(6, 3.0, 2000, s, F=2, max_slots=3000)[0] for s in range(1, 4)]
r3 = [c.pipeline(6, 3.0, 2000, s, F=3)[0] for s in range(1, 4)]
check(all(x is None for x in r2) and all(x is not None for x in r3), "riuso dei turni: F=2 non completa mai, F=3 si")

# pipeline contro salto-salto con 6 stazioni: la pipeline e' molto piu' veloce
pp = [c.pipeline(6, 3.0, 5000, s)[0] for s in range(1, 9)]
ss = [c.salto_salto(6, 3.0, 5000, s) for s in range(1, 5)]
check(all(x is not None for x in pp) and all(x is not None for x in ss), "6 stazioni a 3 dB: pipeline e salto-salto arrivano sempre")
check(statistics.median(pp) * 2 < statistics.median(ss), "6 stazioni a 3 dB: la pipeline e' piu' di due volte piu' veloce (%.0f s contro %.0f s)" % (statistics.median(pp), statistics.median(ss)))

# il tempo della pipeline cresce poco con le stazioni, quello del salto-salto linearmente
t4 = statistics.median(c.pipeline(4, 6.0, 5000, s)[0] for s in range(1, 6))
t8 = statistics.median(c.pipeline(8, 6.0, 5000, s)[0] for s in range(1, 6))
check(t8 < 2 * t4, "pipeline: da 4 a 8 stazioni il tempo meno che raddoppia (%.0f s -> %.0f s)" % (t4, t8))

# inondazione senza conferme: con perdite non completa sempre
fl = [c.pipeline(6, 1.5, 5000, s, ack=False, repeat=3)[0] for s in range(1, 9)]
check(sum(x is None for x in fl) >= 6, "inondazione senza conferme a 1,5 dB: quasi mai completa (%d/8 completano)" % sum(x is not None for x in fl))

print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
