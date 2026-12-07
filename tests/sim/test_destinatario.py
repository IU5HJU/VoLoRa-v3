#!/usr/bin/env python3
"""Invio punto-punto con destinatario (30/11/2026): HELLO e OFFER portano il CALL del destinatario (opzione 5); chi non e' il destinatario (ne' CQ) tace.
python3 -I tests/sim/test_destinatario.py"""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import frame_mesh as fm  # noqa: E402
import img_proto as ip  # noqa: E402
import sim_immagini as sim  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


def hello(sess, dest=None):
    return sim.decode(sim.enc_hello(sess, "IU5HJU", "SX1278", 0x7FFF, 255, 100, opts=[fm.opt_dest(dest)] if dest else None))


def offer(sess, dest=None):
    return sim.decode(sim.enc_offer(sess, "IU5HJU", 0, 1000, 16, 63, 0, 0, [63], 0x1234, opts=[fm.opt_dest(dest)] if dest else None))


def rx(call="IZ5FSN"):
    return ip.Receiver(call, "SX1278", False, 16, "hello")


# ---- opzione
o = fm.opt_dest("iz5fsn")
check(o == (fm.OPT_DEST, b"IZ5FSN") and fm.OPT_DEST == 5, "opzione destinatario: maiuscolo, tipo 5")
try:
    fm.opt_dest("")
    check(False, "destinatario vuoto rifiutato")
except ValueError:
    check(True, "destinatario vuoto rifiutato")
check(hello(1, "IZ5FSN")["opts"] == {5: b"IZ5FSN"}, "HELLO porta il destinatario e si decodifica")
check(offer(1, "CQ")["opts"] == {5: b"CQ"}, "OFFER porta il destinatario e si decodifica")

# ---- destinatario finale (invio via nodo, 06/12/2026)
fo = fm.opt_final("ik5pwr")
check(fo == (fm.OPT_FINAL, b"IK5PWR") and fm.OPT_FINAL == 10, "opzione destinatario finale: maiuscolo, tipo 10")
of = sim.decode(sim.enc_offer(3, "IU5HJU", 0, 1000, 16, 63, 0, 0, [63], 0x1234, opts=[fm.opt_dest("IU5HJU/N"), fm.opt_final("CQ")]))
check(of["opts"] == {5: b"IU5HJU/N", 10: b"CQ"}, "OFFER via nodo: il nodo in opzione 5 e il destinatario finale in opzione 10")
N = ip.Receiver("IU5HJU/N", "SX1278", False, 16, "hello")
N.on_frame(hello(3, "IU5HJU/N"), -100, 5, 0, 10, False)
check(N.on_frame(of, -100, 5, 0, 10, False).frame is not None and N.final_call == "CQ" and N.dest_call == "IU5HJU/N", "il nodo accetta l'OFFER e ricorda il destinatario finale")
O = rx("IZ5FSN")
check(O.on_frame(of, -100, 5, 0, 10, False).frame is None, "una mobile che non e' il nodo ignora l'OFFER via nodo")
S1 = ip.Sender(5, "IU5HJU", "SX1278", False, bytes(2000), [2000], 300, 16, dest="IU5HJU/N", final="IK5PWR")
ro = ip.Sender(5, "IU5HJU", "SX1278", False, bytes(2000), [2000], 300, 16, dest="IU5HJU/N", final="IK5PWR", radio_only=True)
check(ro.offer_opts == [(5, b"IU5HJU/N"), (10, b"IK5PWR"), (11, b"\x01")] and fm.OPT_ROUTE == 11, "NET spento: l'OFFER porta anche l'opzione 11 = 1 (solo radio)")
ro2 = sim.decode(sim.enc_offer(3, "IU5HJU", 0, 1000, 16, 63, 0, 0, [63], 0x1234, opts=[fm.opt_dest("IU5HJU/N"), fm.opt_final("CQ"), fm.opt_route(True)]))
N2 = ip.Receiver("IU5HJU/N", "SX1278", False, 16, "hello")
N2.on_frame(hello(3, "IU5HJU/N"), -100, 5, 0, 10, False); N2.on_frame(ro2, -100, 5, 0, 10, False)
check(N2.radio_only is True and N.radio_only is False, "il nodo vede la richiesta di solo radio; senza opzione 11 puo' usare anche Internet")
check(S1.offer_opts == [(5, b"IU5HJU/N"), (10, b"IK5PWR")] and S1.dest_opts == [(5, b"IU5HJU/N")], "il mittente: HELLO al nodo (opzione 5), OFFER con anche il destinatario finale (opzione 10)")
# ---- ricevitore
R = rx()
check(R.on_frame(hello(10, "IZ5FSN"), -100, 5, 0, 10, False).frame is not None, "destinatario: risponde all'HELLO")
R = rx()
check(R.on_frame(hello(10, "iz5fsn"), -100, 5, 0, 10, False).frame is not None, "destinatario in minuscolo: risponde")
R = rx()
check(R.on_frame(hello(10, "CQ"), -100, 5, 0, 10, False).frame is not None, "CQ: risponde (come prima, finche' non c'e' la consegna a gruppo)")
R = rx()
check(R.on_frame(hello(10), -100, 5, 0, 10, False).frame is not None, "senza destinatario: risponde come prima")
R = rx("IK5XYZ")
check(R.on_frame(hello(10, "IZ5FSN"), -100, 5, 0, 10, False).frame is None, "altro destinatario: tace all'HELLO")
check(R.on_frame(sim.decode(sim.enc_mode_set(10, 6, 4, 1)), -100, 5, 1, 10, False).frame is None, "...e al MODE-SET della stessa sessione")
check(R.on_frame(sim.decode(sim.enc_probe(10, 6, 0, 8)), -100, 5, 2, 10, False).frame is None and R.probe_heard == 0, "...e ignora le PROBE")
check(R.on_frame(offer(10, "IZ5FSN"), -100, 5, 3, 10, False).frame is None and R.info is None, "...e all'OFFER (non la memorizza)")
check(R.on_frame(sim.decode(sim.enc_done(10, "IU5HJU", 1, 1000, 0x1234)), -100, 5, 4, 10, False).frame is None and R.done is None, "...e al DONE")
check(R.on_frame(hello(11), -100, 5, 5, 10, False).frame is not None, "un'altra sessione senza destinatario: risponde")
R = rx("IK5XYZ")
check(R.on_frame(offer(20, "IZ5FSN"), -100, 5, 0, 10, False).frame is None, "OFFER per altri senza aver sentito l'HELLO: tace")
check(R.on_frame(sim.decode(sim.enc_mode_set(20, 6, 4, 1)), -100, 5, 1, 10, False).frame is None, "...e le sessioni ricordate restano ignorate")
R = rx("IK5XYZ")
for s_ in range(100, 106):
    R.on_frame(hello(s_, "IZ5FSN"), -100, 5, 0, 10, False)
check(len(R.ignored) == 4, "si ricordano solo le ultime 4 sessioni")

# ---- simulatore a due stazioni
def run(dest, call_b="IZ5FSN"):
    ch = sim.Channel(-100.0, "costante", rng=random.Random(2))
    s = sim.Simulator(2000, (1 / 3, 2 / 3, 1.0), ch, "SX1278", "SX1278", 900.0, 1, call_b=call_b, dest=dest)
    return s.run()


r = run("IZ5FSN")
check(r.ok and r.layers_delivered == 3 and r.crc_ok, "invio al destinatario giusto: consegnato (%s)" % r.summary())
r = run("CQ")
check(r.ok and r.layers_delivered == 3 and r.crc_ok, "invio a CQ: consegnato come prima")
r = run(None)
check(r.ok and r.layers_delivered == 3 and r.crc_ok, "invio senza destinatario: consegnato come prima")
r = run("IK5XYZ")
check(not r.ok and not r.crc_ok and r.layers_delivered == 0, "invio a un altro destinatario: il ricevitore non risponde, nessuna consegna (%s)" % r.summary())

print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
