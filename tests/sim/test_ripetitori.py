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
# ---- caduta di un ripetitore
fa = 20.0
d3 = r.run(r.due_fasi, 3, 6.0, 6.0, None, 5000, T, fail_at=fa)
p3 = r.run(r.ping_pong, 3, 6.0, 6.0, None, 5000, T, fail_at=fa)
check(d3[2] == 1.0 and p3[2] == 1.0, "3 ripetitori, uno cade a 20 s: completano tutte le prove (due fasi e ping-pong)")
check(p3[0] < d3[0], "3 ripetitori con una caduta: il ping-pong resta piu' veloce delle due fasi (%.0f s contro %.0f s)" % (p3[0], d3[0]))
n3 = r.run(r.ping_pong, 3, 6.0, 6.0, None, 5000, T)
check(p3[0] > 1.3 * n3[0], "la caduta costa al ping-pong (%.0f s contro %.0f s senza caduta)" % (p3[0], n3[0]))
d2 = r.run(r.due_fasi, 2, 6.0, 6.0, None, 5000, T, fail_at=fa)
p2 = r.run(r.ping_pong, 2, 6.0, 6.0, None, 5000, T, fail_at=fa)
check(p2[2] >= 0.9 and p2[0] > 0.95 * d2[0], "2 ripetitori con una caduta: il ping-pong perde il vantaggio (%.0f s contro %.0f s delle due fasi)" % (p2[0], d2[0]))
check(r.owners_dyn(8, 4, [0, 1, 2], [0, 1, 0, 1], [set(), set(), set(), set()]) != [-1] * 8, "assegnazione dinamica dei pezzi senza il ripetitore caduto")
d = r.owners_dyn(6, 3, [0, 1], [0, 1, 0], [{0, 2, 4}, set(), set()])
check(all(x in (0, 1) for x in d) and d[0] == 0 and d[2] == 0, "i pezzi di un gruppo vanno a chi li ha gia' (riserva nel gruppo): %s" % d)

# ---- oggetto oltre i 64 blocchi: la HAVE copre 64 blocchi da base, il ping-pong completa lo stesso
big = r.run(r.ping_pong, 3, 6.0, 6.0, None, 20000, 6)
bd = r.run(lambda c: r.due_fasi(c, True), 3, 6.0, 6.0, None, 20000, 6)
check(big[2] == 1.0 and big[0] < 0.65 * bd[0], "20 kB (84 blocchi, oltre la mappa da 64): il ping-pong completa e resta circa il doppio piu' veloce (%.0f s contro %.0f s)" % (big[0], bd[0]))

print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
