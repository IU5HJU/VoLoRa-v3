#!/usr/bin/env python3
"""Prove del simulatore a tre stazioni (tools/sim_immagini3.py): python3 -I tests/sim/test_sim_tre_stazioni.py"""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import sim_immagini as sim  # noqa: E402
import sim_immagini3 as s3  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


# ---- con zero ricevitori in piu' il simulatore e' identico a quello a due stazioni (30 scenari)
bad = 0
for sc, prx in (("costante", -100), ("costante", -124), ("degrada", -110), ("gradino", -115), ("oscilla", -118)):
    for sd in range(1, 7):
        def mk(cls):
            return cls(5000, (1 / 3, 2 / 3, 1.0), sim.Channel(prx, sc, rng=random.Random(sd + 1)), "SX1278", "SX1262", 900.0, sd)
        a, b = mk(sim.Simulator).run(), mk(s3.Simulator3).run()
        if (a.ok, round(a.time_s, 3), a.layers_delivered, a.fallbacks, a.data_frames) != (b.ok, round(b.time_s, 3), b.layers_delivered, b.fallbacks, b.data_frames):
            bad += 1
check(bad == 0, "senza ricevitori in piu': risultati identici al simulatore a due stazioni (30 scenari, %d diversi)" % bad)

SEEDS = 8


def case(dest, off, prx=-100.0, cap=6.0):
    return s3.run_case(dest, [("IZ5FSN", off, "SX1278")], prx, SEEDS, 2000, cap)


# ---- con destinatario: il secondo ricevitore tace, nessuna collisione, consegna sempre
for off in (0.0, 10.0, -6.0):
    rows = case("IK5XYZ", off)
    check(all(r["dest"] and r["ok"] for r in rows) and sum(r["coll"] for r in rows) == 0 and not any(all(r["other"]) for r in rows),
          "con destinatario, 2° a %+g dB: consegnato %d/%d, nessuna collisione, il 2° non risponde e non riceve" % (off, sum(r["dest"] for r in rows), SEEDS))

# ---- come oggi (senza destinatario): alla pari le risposte si sovrappongono sempre
rows = case(None, 0.0)
check(sum(r["dest"] for r in rows) == 0 and all(r["coll"] > 0 for r in rows), "oggi, 2 ricevitori alla pari: collisioni in tutte le prove, nessuna consegna (%d/%d)" % (sum(r["dest"] for r in rows), SEEDS))
# ---- il piu' forte (10 dB) vince per cattura: il mittente crede di aver consegnato, ma il destinatario non ha l'oggetto
rows = case(None, 10.0)
check(sum(r["believed"] for r in rows) >= SEEDS - 1 and sum(r["dest"] for r in rows) == 0 and sum(all(r["other"]) for r in rows) >= SEEDS - 1,
      "oggi, 2° ricevitore 10 dB piu' forte: il mittente crede ok (%d/%d), ma il destinatario non ha l'oggetto (%d/%d) e ce l'ha il 2°" % (sum(r["believed"] for r in rows), SEEDS, sum(r["dest"] for r in rows), SEEDS))
# ---- soglia di cattura piu' alta: a 10 dB non vince piu' nessuno
rows = case(None, 10.0, cap=12.0)
check(sum(r["believed"] for r in rows) == 0, "cattura a 12 dB: a 10 dB di differenza non si sente nessuno (%d/%d)" % (sum(r["believed"] for r in rows), SEEDS))

print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
