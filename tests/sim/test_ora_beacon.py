#!/usr/bin/env python3
"""Ora dai BEACON (tools/beacon_time.py, tools/sim_ora_beacon.py, BEACON a 16 byte di tools/frame_mesh.py)."""
import os
import statistics
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import beacon_time as bt  # noqa: E402
import frame_mesh as fm  # noqa: E402
import sim_ora_beacon as so  # noqa: E402

fails = 0


def check(c, msg):
    global fails
    print(("ok: " if c else "FALLITO: ") + msg)
    if not c:
        fails += 1


# formato
b7 = fm.enc_beacon("IU5HJU")
b16 = fm.enc_beacon("IU5HJU", 1796134800123, 25, 2)
check(len(b7) == 7 and len(b16) == 16, "BEACON: 7 byte senza ora, 16 con l'ora")
d = fm.decode(b16)
check(d["utc_ms"] == 1796134800123 and d["sigma_ms"] == 25 and d["hops"] == 2 and d["call"] == "IU5HJU", "BEACON con ora: decodifica")
check(fm.decode(b7)["nome"] == "BEACON" and "utc_ms" not in fm.decode(b7), "il BEACON da 7 byte resta valido (senza ora)")
for args in ((1796134800123, 0, 0), (1796134800123, 70000, 0), (1796134800123, 5, 256)):
    try:
        fm.enc_beacon("IU5HJU", *args)
        check(False, "campi fuori campo accettati %r" % (args,))
    except ValueError:
        pass
check(fm.decode(b16[:15]) is None and fm.decode(b16 + b"\0") is None, "lunghezze diverse da 7 e 16 rifiutate")
bad = bytearray(b16); bad[11] = 0xFF; bad[12] = 0xFF   # millisecondi > 999
check(fm.decode(bytes(bad)) is None, "millisecondi oltre 999 rifiutati")

# regole dell'orologio
c = bt.Clock()
check(c.set(1000, bt.SRC_PHONE, 100, 0) and c.sigma_now(0) == 100, "prima ora adottata")
check(not c.set(2000, bt.SRC_PHONE, 150, 0), "incertezza maggiore: non adottata")
check(c.set(3000, bt.SRC_BOARD_GPS, 5, 10, 0) and c.utc_ms(20) == 3010, "incertezza minore: adottata")
check(c.sigma_now(10 + 1000000) == 5 + 20, "deriva di 20 ppm: +20 ms in 1000 s")
check(bt.beacon_time(bt.Clock(), 0) is None, "senza ora niente nel BEACON")
c2 = bt.Clock(); c2.set(5000, bt.SRC_PHONE, 2000, 0)
check(bt.beacon_time(c2, 0) is None, "oltre 1000 ms di incertezza niente nel BEACON")
c3 = bt.Clock()
check(c3.valid is False and bt.on_beacon(c3, {"utc_ms": 1000, "sigma_ms": 5, "hops": 0}, 400.0, 100) and c3.hops == 1 and c3.src == bt.SRC_BEACON, "un BEACON adottato: un salto in piu'")
check(c3.utc_ms(100) == 1400 and c3.sigma_now(100) == 5 + bt.HOP_MS, "ora = ora del BEACON + durata in aria; incertezza + un salto")
check(not bt.on_beacon(bt.Clock(), {"utc_ms": 1000, "sigma_ms": 5, "hops": bt.MAX_HOPS}, 400.0, 0), "oltre il massimo di salti non si adotta")
check(not bt.on_beacon(bt.Clock(), {}, 400.0, 0), "BEACON senza ora ignorato")

# simulatore: l'errore vero resta dentro l'incertezza dichiarata
allv = {i: [] for i in range(6)}
for seed in range(1, 6):
    for i, v in so.run(6, 0.5, 0.1, seed).items():
        allv[i].extend(v)
for i in range(5):
    v = allv[i]
    check(v and sum(1 for x in v if x[0] > x[1]) == 0, "stazione %d: errore sempre dentro l'incertezza (massimo %.1f ms, incertezza mediana %.0f ms)" % (i, max(x[0] for x in v), statistics.median(x[1] for x in v)))
check(not allv[5], "la stazione a 5 salti non ha un'ora (limite di %d salti)" % bt.MAX_HOPS)
med = [statistics.median(x[1] for x in allv[i]) for i in range(5)]
check(all(med[i] < med[i + 1] for i in range(4)), "l'incertezza cresce a ogni salto: %s" % [round(m) for m in med])
# senza il GPS la catena si tiene l'ora, con incertezza maggiore ma dichiarata
lost = so.run(5, 1.0, 0.1, 3, gps_until=600.0)
for i in range(5):
    v = lost[i][-10:]
    check(all(x[0] <= x[1] for x in v), "stazione %d dopo lo spegnimento del GPS: errore %.1f ms dentro l'incertezza %.0f ms" % (i, max(x[0] for x in v), statistics.median(x[1] for x in v)))
print("tutte le prove passate" if not fails else "%d prove fallite" % fails)
sys.exit(1 if fails else 0)
