#!/usr/bin/env python3
"""Portata della voce diretta con modi lenti (tools/sim_voce_portata.py): coerenza del modello, non una misura."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import sim_voce_portata as sv  # noqa: E402

fails = 0


def check(c, msg):
    global fails
    print(("ok: " if c else "FALLITO: ") + msg)
    if not c:
        fails += 1


M = {m[0]: m for m in sv.MODI}
base = sv.BASE
rng = {n: {k: sv.range_for_per(m, n, 0.10) for k, m in M.items()} for n in (2.0, 2.7, 3.5)}
for n in (2.0, 2.7, 3.5):
    r = rng[n]
    g = {k: r[k] / r[base[0]] for k in r}
    check(g["3200 a R6"] > 1.05 and g["3200 a R6"] < 1.6, "n=%g: 3200 a R6 guadagna poco (x%.2f, circa 2,5 dB)" % (n, g["3200 a R6"]))
    check(g["700C a R8"] > g["1200 a R7"] > g["3200 a R6"] > 1.0, "n=%g: ordine dei modi per portata (3200 R6 < 1200 R7 < 700C R8)" % n)
    check(g["450 a R9, pacchetti da 1 s"] > g["700C a R8, pacchetti da 1 s"], "n=%g: il 450 a R9 arriva piu' lontano del 700C a R8" % n)
check(2.0 < rng[2.7]["450 a R9, pacchetti da 1 s"] / rng[2.7][base[0]] < 3.2, "n=2,7: il guadagno massimo e' di circa 2-3 volte (10,5 dB / esponente)")
check(rng[3.5]["450 a R9, pacchetti da 1 s"] / rng[3.5][base[0]] < rng[2.0]["450 a R9, pacchetti da 1 s"] / rng[2.0][base[0]], "con perdita piu' ripida (n alto) il guadagno in distanza e' minore")
# occupazione: i pacchetti corti sui gradini lenti non reggono
check(sv.pi.frame_airtime_s(9, sv.pkt_bytes(450, 0.48)) / 0.48 > 0.9, "450 a R9 con pacchetti da 0,5 s: occupazione oltre il 90 % (non sostenibile)")
check(sv.occupancy(base) < 0.4, "la V2 a 3200 su R5 occupa circa un terzo del canale")
check(all(sv.occupancy(m) < 0.9 for m in sv.MODI), "tutti i modi elencati restano sotto il 90 % di occupazione")
# copertura: scende con la distanza e un modo piu' robusto copre di piu'
d0 = rng[2.7][base[0]]
c = [sv.coverage(d0 * f, base, 2.7, 0.20) for f in (0.5, 1.0, 2.0)]
check(c[0] > c[1] > c[2], "copertura della V2 decrescente con la distanza (%s)" % [round(x, 2) for x in c])
check(sv.coverage(d0 * 1.5, M["450 a R9, pacchetti da 1 s"], 2.7, 0.20) > sv.coverage(d0 * 1.5, base, 2.7, 0.20) + 0.3, "a 1,5 volte la portata V2 il 450 copre molto piu' luoghi")
# calibrazione: la scala dei metri e' un'assunzione
sv.calibrate(2.0)
check(abs(sv.range_for_per(base, 2.7, 0.10) - 2000.0) < 30.0, "calibrazione: la portata V2 a n=2,7 diventa 2 km")
sv.EXTRA_LOSS_DB = 0.0
print("tutte le prove passate" if not fails else "%d prove fallite" % fails)
sys.exit(1 if fails else 0)
