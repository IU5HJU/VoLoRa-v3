#!/usr/bin/env python3
"""Gruppo di 4 con media ponderata e ritentativo (30/11/2026): python3 -I tests/sim/test_gruppo_media.py"""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import img_proto as ip  # noqa: E402
import protocollo_immagini as pi  # noqa: E402
import sim_immagini3 as s3  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


def snd():
    return ip.Sender(1, "IU5HJU", "SX1278", False, bytes(2000), [125], 900.0, 16, group=4)


def reps(levels):
    return [dict(call="S%d" % i, rssi=l, snr=0, chip="SX1278", rung_mask=0x7FFF) for i, l in enumerate(levels)]


allowed = list(range(0, 15))
# ---- scelta del gradino e di chi resta fuori
S = snd()
h = reps([-100.0, -110.0, -120.0, -130.0])
inside, rid = S.weighted_split(h, allowed)
check(all(r["rssi"] - pi.sensitivity_dbm(rid) >= 6.0 for r in inside) and len(inside) >= 1, "dentro solo chi ha almeno 6 dB al gradino scelto (R%d, dentro %d su 4)" % (rid, len(inside)))
check(inside[0]["call"] == "S0", "la stazione piu' forte e' sempre dentro")
h = reps([-100.0, -101.0, -102.0, -103.0])
inside, rid = S.weighted_split(h, allowed)
check(len(inside) == 4, "quattro stazioni con livelli quasi uguali: tutte dentro (R%d)" % rid)
h = reps([-135.0])
inside, rid = S.weighted_split(h, allowed)
check(len(inside) == 1, "una sola stazione debolissima: resta dentro (e' l'unica)")
S.GROUP_WEIGHT = "uguali"
a_in, a_r = S.weighted_split(reps([-100.0, -110.0, -120.0, -130.0]), allowed)
S.GROUP_WEIGHT = "margine"
b_in, b_r = S.weighted_split(reps([-100.0, -110.0, -120.0, -130.0]), allowed)
check(a_r >= b_r, "pesi uguali scelgono un gradino uguale o piu' lento di quello sul margine (R%d contro R%d)" % (a_r, b_r))
S.GROUP_WEIGHT = "margine"
h = [dict(call="X", chip="SX1278", rung_mask=0x7FFF, snr=0)]
inside, rid = S.weighted_split(h, allowed)
check(inside == h and rid is None, "senza misura nell'HELLO: tutte dentro")

# ---- ritentativo: migliore, poi peggiore
S = snd()
S.cover = {"A": -100, "B": -110, "C": -120, "D": -130}
S.outside = ["B", "C", "D"]
S.members = [dict(call="A", alive=True, silent=0, acked=[])]
S.done_got = {0}
check([c for c, _ in S.retry_targets()] == ["B", "D"], "rimaste B, C, D: si propongono la migliore (B) e la peggiore (D)")
S.RETRY_ALL = True
check([c for c, _ in S.retry_targets()] == ["B", "C", "D"], "variante: tutte le rimaste, dalla migliore")
S.RETRY_ALL = False
S.outside = ["C"]
check([c for c, _ in S.retry_targets()] == ["C"], "una sola rimasta: solo quella")
S.outside = []
check(S.retry_targets() == [], "nessuna rimasta: niente ritentativo")
S.done_got = set()
check([c for c, _ in S.leftover()] == ["A"], "partecipante senza conferma del DONE: resta fra le rimaste")

# ---- simulatore
rng = random.Random(7)
rows = []
for sd in range(10):
    lv = sorted((rng.uniform(-132.0, -95.0) for _ in range(4)), reverse=True)
    rows.append((lv, s3.run_group_retry(lv, sd + 1)))
check(all(r["group_ok"] for _, r in rows), "il gruppo riesce sempre per chi e' dentro (%d/10)" % sum(r["group_ok"] for _, r in rows))
check(all(sum(r["final"]) >= sum(r["after_group"]) for _, r in rows), "il ritentativo non toglie mai l'oggetto a nessuno")
check(all(not any(r["after_group"][i] for i, c in enumerate(["IK5XYZ", "IZ5FSN", "IW5ABC", "IK5DEF"]) if c in r["outside"]) for _, r in rows), "chi e' fuori dalla media non riceve nel gruppo (tace)")
check(all((len(r["targets"]) == 0) or (r["targets"][0] != r["targets"][-1] or len(r["targets"]) == 1) for _, r in rows), "ritentativi senza ripetizioni")
check(all(r["targets"] == sorted(r["targets"], key=lambda c: ["IK5XYZ", "IZ5FSN", "IW5ABC", "IK5DEF"].index(c)) or len(r["targets"]) == 2 for _, r in rows), "ritentativi in ordine di copertura (i livelli sono ordinati dal migliore: la migliore ha l'indice piu' basso)")
mean_g = sum(sum(r["after_group"]) for _, r in rows) / 10
mean_f = sum(sum(r["final"]) for _, r in rows) / 10
check(mean_f > mean_g, "il ritentativo serve altre stazioni (%.2f -> %.2f su 4)" % (mean_g, mean_f))
# variante: ritenta tutte
ip.Sender.RETRY_ALL = True
rng = random.Random(7)
ok_all = 0
for sd in range(10):
    lv = sorted((rng.uniform(-132.0, -95.0) for _ in range(4)), reverse=True)
    ok_all += sum(s3.run_group_retry(lv, sd + 1)["final"]) == 4
ip.Sender.RETRY_ALL = False
check(ok_all == 10, "variante 'ritenta tutte le rimaste': tutte e 4 servite in 10 prove su 10 (%d/10)" % ok_all)

print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
