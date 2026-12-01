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
    """Risposte all'HELLO come le decodifica il mittente: RSSI a 8 bit (fermo a -128) e SNR dal livello vero al gradino di incontro (R10)."""
    return [dict(call="S%d" % i, rssi=max(-128, round(l)), snr=round(l - pi.noise_floor_dbm(10)), chip="SX1278", rung_mask=0x7FFF) for i, l in enumerate(levels)]


allowed = list(range(0, 15))
# ---- scelta del gradino e di chi resta fuori
S = snd()
h = reps([-100.0, -110.0, -120.0, -130.0])
inside, rid = S.weighted_split(h, allowed)
check(all(r["rssi"] - pi.sensitivity_dbm(rid) >= S.GROUP_INSIDE_DB for r in inside) and len(inside) >= 1, "dentro solo chi ha almeno %g dB al gradino scelto (R%d, dentro %d su 4)" % (S.GROUP_INSIDE_DB, rid, len(inside)))
check(inside[0]["call"] == "S0", "la stazione piu' forte e' sempre dentro")
h = reps([-100.0, -101.0, -102.0, -103.0])
inside, rid = S.weighted_split(h, allowed)
check(len(inside) == 4, "quattro stazioni con livelli quasi uguali: tutte dentro (R%d)" % rid)
h = reps([-135.0])
inside, rid = S.weighted_split(h, allowed)
check(len(inside) == 1, "una sola stazione debolissima: resta dentro (e' l'unica)")
check(ip.Sender.GROUP_WEIGHT == "debole" and ip.Sender.GROUP_INSIDE_DB == 3.0 and not ip.Sender.RETRY_ALL, "valori di partenza decisi il 30/11/2026: pesi sul piu' debole, dentro con 3 dB, migliore e peggiore")
S.GROUP_WEIGHT = "uguali"
a_in, a_r = S.weighted_split(reps([-100.0, -110.0, -120.0, -130.0]), allowed)
S.GROUP_WEIGHT = "margine"
b_in, b_r = S.weighted_split(reps([-100.0, -110.0, -120.0, -130.0]), allowed)
check(a_r >= b_r, "pesi uguali scelgono un gradino uguale o piu' lento di quello sul margine (R%d contro R%d)" % (a_r, b_r))
S.GROUP_WEIGHT = "debole"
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
def prove(n=10):
    rng = random.Random(7)
    out = []
    for sd in range(n):
        lv = sorted((rng.uniform(-132.0, -95.0) for _ in range(4)), reverse=True)
        out.append((lv, s3.run_group_retry(lv, sd + 1)))
    return out


calls = ["IK5XYZ", "IZ5FSN", "IW5ABC", "IK5DEF"]
rows = prove()
check(all(r["group_ok"] for _, r in rows), "valori di partenza: il gruppo riesce sempre per chi e' dentro (%d/10)" % sum(r["group_ok"] for _, r in rows))
check(all(sum(r["final"]) == 4 for _, r in rows), "valori di partenza: dopo il ritentativo tutte e 4 le stazioni hanno l'oggetto (%s)" % [sum(r["final"]) for _, r in rows])
check(sum(sum(r["after_group"]) for _, r in rows) / 10 >= 3.0, "valori di partenza: il gruppo serve in media almeno 3 stazioni su 4 (%.2f)" % (sum(sum(r["after_group"]) for _, r in rows) / 10))
check(all(not any(r["after_group"][calls.index(c)] for c in r["outside"]) for _, r in rows), "chi e' fuori dalla media non riceve nel gruppo (tace)")
check(all(sum(r["final"]) >= sum(r["after_group"]) for _, r in rows), "il ritentativo non toglie mai l'oggetto a nessuno")
check(all(r["targets"] == sorted(r["targets"], key=calls.index) for _, r in rows), "ritentativi dalla copertura migliore (i livelli sono ordinati dal migliore)")

# la regola della prima versione (pesi sul margine, dentro con 6 dB): il ritentativo serve, ma lascia indietro le intermedie
old = (ip.Sender.GROUP_WEIGHT, ip.Sender.GROUP_INSIDE_DB, ip.Sender.RETRY_ALL)
ip.Sender.GROUP_WEIGHT, ip.Sender.GROUP_INSIDE_DB = "margine", 6.0
rows = prove()
mean_g = sum(sum(r["after_group"]) for _, r in rows) / 10
mean_f = sum(sum(r["final"]) for _, r in rows) / 10
check(mean_f > mean_g and mean_f < 4.0, "regola della prima versione: il ritentativo serve altre stazioni (%.2f -> %.2f su 4) ma non tutte" % (mean_g, mean_f))
ip.Sender.RETRY_ALL = True
rows = prove()
check(all(sum(r["final"]) == 4 for _, r in rows), "regola della prima versione, ritenta tutte le rimaste: 4 su 4 in 10 prove su 10")
ip.Sender.GROUP_WEIGHT, ip.Sender.GROUP_INSIDE_DB, ip.Sender.RETRY_ALL = old

print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
