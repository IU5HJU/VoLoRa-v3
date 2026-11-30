#!/usr/bin/env python3
"""Due salti con ripetitori in parallelo (tools/sim_ripetitori.py): python3 -I tests/sim/test_ripetitori.py"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import sim_ripetitori as r  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


K = r.owners(21, 3)
check(sorted(set(K)) == [0, 1, 2] and all(0 <= x < 3 for x in K), "a ogni pezzo il suo ripetitore (3 ripetitori: tutti usati)")
check(r.owners(10, 1) == [0] * 10, "un ripetitore: tutti i pezzi a lui")
check(r.run(r.ping_pong, 2, 6.0, 6.0, None, 3000, 4) == r.run(r.ping_pong, 2, 6.0, 6.0, None, 3000, 4), "stesso seme, stesso risultato")

T = 12
da = r.run(lambda c: r.due_fasi(c, True), 2, 6.0, 6.0, None, 5000, T)
db = r.run(r.ping_pong, 2, 6.0, 6.0, None, 5000, T)
check(da[2] == 1.0 and db[2] == 1.0, "ripetitori separati: completano tutte le prove (due fasi e ping-pong)")
check(db[0] < 0.65 * da[0], "due ripetitori separati: il ping-pong impiega meno di 0,65 del tempo delle due fasi (%.0f s contro %.0f s)" % (db[0], da[0]))
dc = r.run(r.ping_pong, 2, 6.0, 6.0, 6.0, 5000, T)
check(dc[2] == 1.0 and 0.9 * da[0] <= dc[0] <= 1.15 * da[0], "ripetitori vicini (si coprono): niente sovrapposizione, tempo come le due fasi (%.0f s contro %.0f s)" % (dc[0], da[0]))
d1 = r.run(r.ping_pong, 1, 6.0, 6.0, None, 5000, T)
d1a = r.run(lambda c: r.due_fasi(c, True), 1, 6.0, 6.0, None, 5000, T)
check(d1[0] > 0.9 * d1a[0], "un solo ripetitore non puo' ricevere e trasmettere insieme: nessun vantaggio (%.0f s contro %.0f s)" % (d1[0], d1a[0]))
d4 = r.run(r.ping_pong, 4, 6.0, 6.0, None, 5000, T)
check(d4[2] == 1.0 and d4[0] < 0.65 * da[0], "quattro ripetitori separati: ping-pong ancora veloce (%.0f s)" % d4[0])
check(r.run(r.ping_pong, 2, 3.0, 3.0, None, 5000, T)[2] == 1.0, "margini bassi (3 dB): il ping-pong completa")
print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
