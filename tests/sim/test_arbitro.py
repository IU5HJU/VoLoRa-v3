"""Arbitro del nodo fra voce V2 e dati V3 (tools/sim_arbitro.py, 05/12/2026, Road9 della roadmap del nodo): la voce non si interrompe mai, le finestre rispettano la cadenza, la regola del silenzio riduce la voce persa,
le sessioni durano come previsto e la voce ha sempre la precedenza.   python3 -I tests/sim/test_arbitro.py"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import sim_arbitro as sa  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    fails += 0 if c else 1


def overlaps_start(voice, intervals):
    """Quante volte i dati cominciano mentre un over e' in corso (la voce verrebbe interrotta)."""
    return sum(1 for x, _ in intervals for a, b in voice if a <= x < b)


for quiet in (0.0, 30.0):
    bad = 0
    for seed in range(1, 11):
        import random
        voice = sa.make_voice(30, 6 * 3600.0, random.Random(seed))
        ar = sa.Arbiter(voice, 6 * 3600.0, quiet=quiet, max_slip=60.0)
        ar.run_windows()
        bad += overlaps_start(voice, ar.data_intervals)
    check(bad == 0, f"silenzio {quiet:.0f} s: i dati non cominciano mai in mezzo a un over (la voce non si interrompe)")
# nessuna voce, nessuna perdita: finestre esattamente a cadenza
ar = sa.Arbiter([], 3600.0)
iv = ar.run_windows()
check(len(iv) == 60 and all(abs(iv[i + 1][0] - iv[i][0] - 60.0) < 1e-9 for i in range(59)) and all(abs(y - x - 10.0) < 1e-9 for x, y in iv), "senza voce: 60 finestre di 10 s a cadenza di 60 s")
check(abs(sum(y - x for x, y in iv) / 3600.0 - 1 / 6) < 1e-3, "tempo ai dati 16,7 %")
# voce persa: con le pause naturali di un QSO (3-25 s) 5 s di silenzio non servono, 30 s si
LONG = (3.0, 25.0)
def lost(q, rate=20, cadence=60.0, pause=LONG):
    rs = [sa.windows_only(rate, s, quiet=q, cadence=cadence, max_slip=60.0, pause=pause) for s in range(1, 21)]
    return sum(r["voice_lost"] for r in rs) / sum(r["voice_total"] for r in rs)
l0, l5, l30 = lost(0.0), lost(5.0), lost(30.0)
check(0.06 < l0 < 0.20, f"a cadenza fissa a 20 over all'ora si perde il {100 * l0:.1f} % della voce")
check(l5 > 0.8 * l0, f"con pause lunghe 5 s di silenzio NON bastano ({100 * l5:.1f} % contro {100 * l0:.1f} %)")
check(l30 < l0 / 2.5, f"con 30 s di silenzio la voce persa scende a meno di due quinti ({100 * l30:.1f} % contro {100 * l0:.1f} %)")
# cadenze: piu' rare, meno voce persa
l120 = lost(0.0, cadence=120.0)
check(l120 < l0 * 0.65, f"a 120 s la voce persa e' circa la meta' di quella a 60 s ({100 * l120:.1f} %)")
# il silenzio costa finestre saltate quando c'e' molta voce
rs = [sa.windows_only(60, s, quiet=30.0, max_slip=60.0, pause=LONG) for s in range(1, 11)]
check(sum(r["skipped"] for r in rs) > 0, "con molta voce e 30 s di silenzio alcune finestre si saltano")
# slittamento: mai oltre il massimo
rs = [sa.windows_only(60, s, quiet=30.0, max_slip=60.0, pause=LONG) for s in range(1, 11)]
check(max(x for r in rs for x in r["slips"]) <= 60.0 + 1e-9, "una finestra non slitta mai oltre il massimo (60 s con il silenzio di 30 s): poi si salta")
# sessioni
ss = [sa.session(20, s) for s in range(1, 21)]
check(all(r["duration"] >= r["ideal"] - 1e-9 for r in ss), "una sessione non dura mai meno del tempo di radio (aria + 8 s di incontro)")
mean = sum(r["duration"] for r in ss) / len(ss)
check(150 < mean < 180, f"sessione da 120 s di radio con voce a 20 over/ora: circa 162 s ({mean:.0f} s)")
check(all(r["voice_lost"] / r["voice_total"] < 0.02 for r in ss), "la sessione sottrae meno del 2 % della voce")
sv = [sa.session(0, s) for s in range(1, 6)]
check(all(abs(r["waits"]) < 1e-9 for r in sv), "senza voce la sessione non aspetta mai")
sys.exit(1 if fails else 0)
