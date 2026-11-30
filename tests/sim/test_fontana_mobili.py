#!/usr/bin/env python3
"""Studio fontana contro selettiva (tools/sim_fontana_mobili.py): python3 -I tests/sim/test_fontana_mobili.py"""
import os
import random
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import sim_fontana_mobili as sf  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


P6, P10 = sf.params(6, 5000), sf.params(10, 5000)
check(P6["K"] == 21 and P10["K"] == 79, "5000 B: 21 simboli da 240 B a R6, 79 da 64 B a R10")
check([g for _, g in sf.gens(70, 32)] == [32, 32, 6], "generazioni da 32 simboli al massimo")

# senza perdite i due schemi mandano esattamente i simboli sorgente
r = random.Random(1)
check(sf.selettiva(P6, [0.0], 32, r)[1] == 21 and sf.fontana_fb(P6, [0.0], 32, r)[1] == 21, "senza perdite: 21 frame per tutti e due")

# un ricevitore: la fontana costa un poco di piu' (rango dei codici casuali), mai meno della meta' ne' il doppio
T = 30
_, ts, fs, tf, ff = sf.run(6, 5000, [0.2], 32, T)
check(fs <= ff <= 1.6 * fs and 0.8 * ts <= tf <= 1.6 * ts, "1 ricevitore al 20%%: selettiva %.0f s / %.1f frame, fontana %.0f s / %.1f frame" % (ts, fs, tf, ff))

# molti ricevitori a gradino lento: la fontana manda meno frame
_, ts, fs, tf, ff = sf.run(10, 5000, [0.1, 0.12, 0.15, 0.18, 0.2, 0.23, 0.26, 0.3], 32, T)
check(ff < fs, "8 ricevitori a R10: la fontana manda meno frame (%.0f contro %.0f)" % (ff, fs))

# due trasmettitori non coordinati: i doppioni costano alla selettiva
rng = random.Random(5)
loss = [0.1, 0.15, 0.2, 0.3]
sm = statistics.mean(sf.selettiva_multi(P10, loss, 2, rng)[1] for _ in range(T))
su = statistics.mean(sf.selettiva(P10, loss, 32, rng)[1] for _ in range(T))
fm_ = statistics.mean(sf.fontana_multi(P10, loss, 2, 32, rng)[1] for _ in range(T))
check(sm > su and fm_ < sm, "2 trasmettitori non coordinati: selettiva a caso %.0f frame (contro %.0f con uno), fontana %.0f" % (sm, su, fm_))

# carosello senza ritorno: la probabilita' sale con la riparazione
rng = random.Random(3)
pr = {}
for eps in (0.1, 1.0):
    pr[eps] = sum(sf.carosello(P6, loss, 32, eps, rng)[0] for _ in range(100)) / 100.0
check(pr[0.1] < 0.2 and pr[1.0] > 0.9, "carosello: riuscita %.0f %% con 10 %% di riparazione, %.0f %% con 100 %%" % (100 * pr[0.1], 100 * pr[1.0]))

print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
