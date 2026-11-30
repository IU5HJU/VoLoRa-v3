#!/usr/bin/env python3
"""Mobile in movimento fra due nodi isofrequenza (tools/sim_mobile_iso.py): python3 -I tests/sim/test_mobile_iso.py"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import sim_mobile_iso as mi  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


# determinismo
a = mi.selettiva(10, 5000, 60.0, 50.0, 12.0, 32.0, 5)
b = mi.selettiva(10, 5000, 60.0, 50.0, 12.0, 32.0, 5)
check(a == b, "stesso seme, stesso risultato (selettiva)")
check(mi.fontana_carosello(10, 5000, 60.0, 50.0, 12.0, 32.0, 5) == mi.fontana_carosello(10, 5000, 60.0, 50.0, 12.0, 32.0, 5), "stesso seme, stesso risultato (fontana)")

# vicino a un nodo, segnale forte: tutti e tre completano; la selettiva non perde tempo con i turni
sel = mi.selettiva(6, 5000, 60.0, 50.0, 1.0, 2.0, 1)
fon = mi.fontana_carosello(6, 5000, 60.0, 50.0, 1.0, 2.0, 1)
lib = mi.fontana_libera(6, 5000, 60.0, 50.0, 1.0, 2.0, 1)
check(sel[0] is not None and fon[0] is not None and lib[0] is not None, "vicino al nodo A a R6: tutti completano")
check(sel[0] <= fon[0], "vicino a un nodo la selettiva e' piu' veloce del carosello a turni (meta' dei turni e' del nodo che non si sente): %.0f s contro %.0f s" % (sel[0], fon[0]))
check(lib[0] <= fon[0] + 1e-9, "nodi liberi (senza turni) non piu' lenti dei turni dove si sente un nodo solo: %.0f s contro %.0f s" % (lib[0], fon[0]))

# statistica su 40 percorsi a R10 (zona debole): la selettiva arriva sempre e prima
rs, rf, rl = mi.confronto(10, 5000, 60.0, 50.0, 20.0, 40)
arr = lambda r: sum(x[0] is not None for x in r)  # noqa: E731
med = lambda r: sorted(x[0] for x in r if x[0] is not None)[len([x for x in r if x[0] is not None]) // 2]  # noqa: E731
check(arr(rs) == 40 and arr(rf) == 40, "R10, 20 km a 50 km/h: la mobile completa in tutti i 40 percorsi con selettiva e con fontana a turni (%d, %d)" % (arr(rs), arr(rf)))
check(med(rs) < med(rf), "R10: tempo mediano selettiva %.0f s < fontana a turni %.0f s" % (med(rs), med(rf)))
check(arr(rl) >= 30, "R10: la fontana a nodi liberi completa nella maggior parte dei percorsi (%d/40; dove i due livelli sono simili si sovrappongono)" % arr(rl))

# fuori portata: nessuno completa
check(isinstance(mi.selettiva(10, 5000, 60.0, 50.0, 28.0, 32.0, 1), tuple), "percorso corto in zona debolissima: nessun errore")
print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
