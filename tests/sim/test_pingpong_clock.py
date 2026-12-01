#!/usr/bin/env python3
"""Ping-pong a orologio con stazioni indipendenti (tools/sim_pingpong_clock.py): ognuna decide solo da ora UTC, GRUPPO e frame sentiti."""
import os
import statistics
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import pingpong as pp  # noqa: E402
import sim_pingpong_clock as sp  # noqa: E402
import sim_ripetitori as sr  # noqa: E402
import sim_ripetitori_frame as srf  # noqa: E402

fails = 0


def check(c, msg):
    global fails
    print(("ok: " if c else "FALLITO: ") + msg)
    if not c:
        fails += 1


# la finestra di chiusura per slot vuoti e' un giro intero di turni
check(pp.idle_limit([0, 1], [0, 1]) == 2, "idle_limit con un ripetitore per gruppo")
check(pp.idle_limit([0, 1, 2, 3, 4], [0, 1, 0, 1, 0]) == 6, "idle_limit con 3 ripetitori in un gruppo")
for m, msr in ((3, 6.0), (4, 6.0), (3, 3.0), (4, 3.0)):
    base = [srf.ping_pong_frame(sr.Ctx(m, msr, msr, None, 5000, 1000 + i), 5000) for i in range(6)]
    tb = statistics.median(r[0] - r[2]["t_setup"] for r in base if r[0])
    for spread in (0.005, 0.05):
        res = [sp.run(m, msr, msr, 5000, s, spread) for s in range(1, 9)]
        ts = [r[0] for r in res if r[1]]
        check(len(ts) == len(res), "%d ripetitori a %g dB, scarto +-%d ms: %d/8 con oggetto intero" % (m, msr, spread * 1000, len(ts)))
        if ts:
            med = statistics.median(ts)
            check(med <= tb * 1.7 + 10, "%d ripetitori a %g dB, +-%d ms: %.0f s contro %.0f s dell'omniscente" % (m, msr, spread * 1000, med, tb))
# lo scarto d'orologio oltre la guardia fa perdere i frame; con la guardia adatta (2 x scarto) si recupera
bad = [sp.run(4, 6.0, 6.0, 5000, s, 0.3)[1] for s in range(1, 13)]
good = [sp.run(4, 6.0, 6.0, 5000, s, 0.3, guard=0.65)[1] for s in range(1, 13)]
check(sum(bad) <= 9, "+-300 ms con guardia 150 ms: %d/12 riuscite (devono mancarne)" % sum(bad))
check(sum(good) >= 10, "+-300 ms con guardia 650 ms: %d/12 riuscite" % sum(good))
# un ripetitore cade a meta': S lo dichiara caduto dopo 2 finestre senza HAVE, rimanda il GRUPPO con revisione + 1 e gli altri finiscono
import random  # noqa: E402
for m in (3, 4):
    res = [sp.run(m, 6.0, 6.0, 5000, s, 0.05, fail=(random.Random(s).randrange(m), 20.0)) for s in range(1, 9)]
    check(all(r[1] for r in res), "%d ripetitori, uno cade a 20 s: %d/8 con oggetto intero" % (m, sum(r[1] for r in res)))
    check(all(len(r[2].alive) == m - 1 for r in res), "%d ripetitori: S dichiara caduto il ripetitore mancante" % m)
    check(all(r[2].rev >= 1 for r in res), "%d ripetitori: il GRUPPO passa a revisione >= 1" % m)
print("tutte le prove passate" if not fails else "%d prove fallite" % fails)
sys.exit(1 if fails else 0)
