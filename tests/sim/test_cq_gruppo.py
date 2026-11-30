#!/usr/bin/env python3
"""CQ di gruppo con risposte a turni (30/11/2026): python3 -I tests/sim/test_cq_gruppo.py"""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import frame_mesh as fm  # noqa: E402
import img_proto as ip  # noqa: E402
import sim_immagini as sim  # noqa: E402
import sim_immagini3 as s3  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


# ---- codec e slot
check(fm.fmix32(0) == 0 and fm.fmix32(1) == 0x514E28B7, "fmix32 (MurmurHash3): valori noti")
check(all(0 <= fm.slot_of("IZ5FSN", r, 8) < 8 for r in range(256)) and fm.slot_of("iz5fsn", 3, 8) == fm.slot_of("IZ5FSN", 3, 8), "slot da 0 a 7, maiuscole e minuscole uguali")
check(len({fm.slot_of("IZ5FSN", r, 8) for r in range(16)}) > 4, "il giro cambia lo slot")
check(fm.opt_slots(8, 2) == (fm.OPT_SLOTS, bytes([8, 2])) and fm.OPT_SLOTS == 6 and fm.OPT_GROUP == 7, "opzione slot (tipo 6) e gruppo (tipo 7)")
g = fm.opt_group(["iz5fsn", "IK5XYZ"])
check(fm.unpack_group(g[1]) == ["IZ5FSN", "IK5XYZ"], "elenco dei partecipanti: andata e ritorno")
for bad in ([], ["A"] * 9, ["", "A"]):
    try:
        fm.opt_group(bad)
        check(False, "elenco non valido rifiutato %r" % (bad,))
    except ValueError:
        check(True, "elenco non valido rifiutato %r" % (bad,))

# ---- ricevitore
def hello(sess, rnd, known=None):
    o = [fm.opt_dest("CQ"), fm.opt_slots(8, rnd)] + ([fm.opt_group(known)] if known else [])
    return sim.decode(sim.enc_hello(sess, "IU5HJU", "SX1278", 0x7FFF, 255, 100, opts=o))


def offer(sess, calls):
    return sim.decode(sim.enc_offer(sess, "IU5HJU", 0, 1000, 16, 63, 0, 0, [63], 0x1234, opts=[fm.opt_dest("CQ"), fm.opt_group(calls)]))


R = ip.Receiver("IZ5FSN", "SX1278", False, 16, "hello")
rep = R.on_frame(hello(9, 2), -100, 5, 0, 10, False)
check(rep.frame is not None and R.reply_slot() == fm.slot_of("IZ5FSN", 2, 8), "HELLO CQ: risponde nello slot del giro")
rep = R.on_frame(hello(9, 3, ["IK5XYZ", "iz5fsn"]), -100, 5, 1, 10, False)
check(rep.frame is None, "HELLO CQ con il proprio nominativo fra i gia' sentiti: tace")
rep = R.on_frame(hello(9, 3, ["IK5XYZ"]), -100, 5, 2, 10, False)
check(rep.frame is not None and R.reply_slot() == fm.slot_of("IZ5FSN", 3, 8), "HELLO CQ senza di lui fra i gia' sentiti: risponde nel nuovo slot")
rep = R.on_frame(offer(9, ["IK5XYZ", "IW5ABC", "IZ5FSN"]), -100, 5, 3, 10, False)
check(rep.frame is not None and R.slot == 2 and R.reply_slot() == 2, "OFFER con l'elenco: risponde e il suo slot e' la posizione nell'elenco (2)")
check(R.on_frame(sim.decode(sim.enc_mode_set(9, 6, 4, 0)), -100, 5, 4, 10, False).frame is not None, "da membro risponde al MODE-SET")
R = ip.Receiver("IZ5FSN", "SX1278", False, 16, "hello")
R.on_frame(hello(9, 0), -100, 5, 0, 10, False)
check(R.on_frame(offer(9, ["IK5XYZ", "IW5ABC"]), -100, 5, 1, 10, False).frame is None, "OFFER con un elenco senza di lui: tace")
check(R.on_frame(sim.decode(sim.enc_mode_set(9, 6, 4, 0)), -100, 5, 2, 10, False).frame is None, "...e tace anche al MODE-SET")
R = ip.Receiver("IZ5FSN", "SX1278", False, 16, "hello")
R.on_frame(hello(9, 0), -100, 5, 0, 10, False)
check(R.on_frame(sim.decode(sim.enc_mode_set(9, 6, 4, 0)), -100, 5, 1, 10, False).frame is None, "candidato che non ha sentito l'OFFER: tace al MODE-SET")
R = ip.Receiver("IZ5FSN", "SX1278", False, 16, "hello", accept=False)
R.on_frame(hello(9, 0), -100, 5, 0, 10, False)
check(R.on_frame(offer(9, ["IZ5FSN"]), -100, 5, 1, 10, False).frame is None, "ricevitore che non accetta: tace all'OFFER")
R = ip.Receiver("IZ5FSN", "SX1278", False, 16, "hello", max_bytes=500)
R.on_frame(hello(9, 0), -100, 5, 0, 10, False)
check(R.on_frame(offer(9, ["IZ5FSN"]), -100, 5, 1, 10, False).frame is None, "oggetto oltre il massimo del ricevitore: tace")

# ---- simulatore
SEEDS = 6
def grp(n, prx=-100.0, size=2000, spread=0.0):
    return s3.run_group(n, prx, SEEDS, size, spread=spread)


for n in (1, 2, 3, 5, 8):
    rows = grp(n)
    check(all(r["ok"] and r["n_ok"] == n for r in rows), "gruppo di %d ricevitori alla pari: consegnato a tutti in tutte le prove (%d/%d)" % (n, sum(r["n_ok"] == n for r in rows), SEEDS))
rows = grp(4, spread=10.0)
check(all(r["ok"] and r["n_ok"] == 4 for r in rows), "4 ricevitori con 10 dB di differenza: consegnato a tutti")
rows = grp(4, -110.0, spread=25.0)
check(all(r["ok"] and r["n_ok"] >= 1 for r in rows), "4 ricevitori con 25 dB di differenza a -110 dBm: il mittente riesce e consegna almeno a quelli che si sentono (%s)" % [r["n_ok"] for r in rows])

# rifiuto: tace e non e' contato; gli altri ricevono
for sd in range(1, 4):
    ch = sim.Channel(-100.0, "costante", rng=random.Random(sd))
    s = s3.Simulator3(2000, (1 / 3, 2 / 3, 1.0), ch, "SX1278", "SX1278", 900.0, sd, group=8, extra=[("IZ5FSN", 0.0, "SX1278", {"accept": False}), ("IW5ABC", 0.0, "SX1278")])
    r = s.run()
    d = s.delivered()
    check(r.ok and d == [True, False, True] and [m["alive"] for m in s.sender.members].count(True) == 2, "un ricevitore rifiuta (seme %d): gli altri due ricevono, il rifiutante no (%s)" % (sd, d))

# nessun ricevitore in portata
ch = sim.Channel(-100.0, "costante", rng=random.Random(1))
s = s3.Simulator3(2000, (1 / 3, 2 / 3, 1.0), ch, "SX1278", "SX1278", 900.0, 1, group=8, max_time_s=3000.0)
for rx in s.rxs:
    rx.node.rung = 5                  # nessuno ascolta a R10
r = s.run()
check(not r.ok and "incontro" in r.reason, "nessuno ascolta: nessun incontro (%s)" % r.reason)

# determinismo
a = [round(x["t"], 3) for x in grp(3)]
b = [round(x["t"], 3) for x in grp(3)]
check(a == b, "stesso seme, stesso risultato")

print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
