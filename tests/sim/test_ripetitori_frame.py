#!/usr/bin/env python3
"""Ping-pong con ripetitori a frame veri (tools/sim_ripetitori_frame.py): sessione propria di ogni ripetitore con D, una mappa sola in D, ruolo nell'OFFER; i tempi devono
essere dello stesso ordine dello studio a slot (tools/sim_ripetitori.py) piu' il costo d'avvio (GRUPPO, OFFER, ACCEPT, HELLO/OFFER/ACCEPT di ogni ripetitore)."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import frame_mesh as fm  # noqa: E402
import img_frames as imf  # noqa: E402
import img_proto as ip  # noqa: E402
import sim_ripetitori as sr  # noqa: E402
import sim_ripetitori_frame as sf  # noqa: E402

fails = 0


def check(c, msg):
    global fails
    if not c:
        fails += 1
        print("FALLITO:", msg)


# opzione ruolo
t, v = fm.opt_role([1, 0, 1])
check(t == fm.OPT_ROLE and v == b"\x01\x00\x01", "opt_role")
for bad in ([], [2], [1] * 9):
    try:
        fm.opt_role(bad)
        check(False, "opt_role accetta %r" % (bad,))
    except ValueError:
        pass
# il ruolo: un OFFER per D porta l'elenco; chi e' nell'elenco col ruolo 1 non lo ignora, chi no si'
offer = imf.enc_offer(7, "IU5HJU", 0, 100, 16, 7, 0, 0, [7], 1, opts=[fm.opt_dest("IK5DST"), fm.opt_group(["IZ5R00", "IZ5R01"]), fm.opt_role([1, 0])])
d = imf.decode(offer)
r0, r1, ext = ip.Receiver("IZ5R00", "SX1278", False, 16, "hello"), ip.Receiver("IZ5R01", "SX1278", False, 16, "hello"), ip.Receiver("IW5EXT", "SX1278", False, 16, "hello")
check(not r0.not_for_me(d), "il ripetitore dell'elenco con ruolo 1 non deve ignorare l'OFFER")
check(r1.not_for_me(d), "chi e' nell'elenco col ruolo 0 non e' ripetitore: l'OFFER e' per D")
check(ext.not_for_me(d), "chi non e' nell'elenco ignora l'OFFER")
check(r0.on_frame(d, -100.0, 5.0, 0.0, 10, False).frame is not None, "il ripetitore risponde ACCEPT")

# opzione 9 (02/12/2026): D impara dall'OFFER di un ripetitore quanti sono, la guardia e il gradino del ping-pong
t9, v9 = fm.opt_pp(4, 150, 9)
check(t9 == fm.OPT_PP and v9 == bytes([4, 15, 9]), "opt_pp: 4 ripetitori, guardia 150 ms (15 x 10 ms), gradino 9")
rd = ip.Receiver("IK5DST", "SX1278", False, 16, "hello")
rd.on_frame(imf.decode(imf.enc_offer(0x5200, "IZ5R00", 0, 100, 16, 7, 0, 0, [7], 1, opts=[fm.opt_dest("IK5DST"), fm.opt_pp(4, 150, 9)])), -100.0, 5.0, 0.0, 10, False)
check(rd.pp == dict(relays=4, guard_ms=150, rung=9) and rd.dest_call == "IK5DST", "D legge dall'OFFER i parametri del ping-pong e il destinatario")
for bad in ((0, 150, 9), (9, 150, 9), (4, 2600, 9), (4, 150, 15)):
    try:
        fm.opt_pp(*bad); check(False, "opt_pp accetta %r" % (bad,))
    except ValueError:
        pass
for msr, mrd in ((6.0, 6.0), (3.0, 3.0)):
    for m in (3, 4):
        t_f, fr, n, ok = sf.run(m, msr, mrd, None, 5000, 10)
        t_s = sr.run(sr.ping_pong, m, msr, mrd, None, 5000, 10)[0]
        check(n == 1.0 and ok == 10, "S-R %g R-D %g %d ripetitori: %d/10 con CRC giusto, riuscite %.0f %%" % (msr, mrd, m, ok, 100 * n))
        check(t_f is not None and t_s <= t_f <= t_s * 1.5 + 30, "S-R %g R-D %g %d ripetitori: tempo %s contro lo studio a slot %s" % (msr, mrd, m, t_f, t_s))
# D unisce le sessioni di tutti i ripetitori in un solo oggetto
c = sr.Ctx(4, 6.0, 6.0, None, 5000, 5)
tt, fr, info = sf.ping_pong_frame(c, 5000)
check(info.get("ok") and info["sessions"] == 4, "D unisce 4 sessioni: %r" % (info,))
# un ripetitore cade a meta': gli altri finiscono
t_f, fr, n, ok = sf.run(4, 6.0, 6.0, None, 5000, 10, fail_at=20.0)
check(n == 1.0 and ok == 10, "caduta di un ripetitore: %d/10 con CRC giusto" % ok)
print("tutte le prove passate" if not fails else "%d prove fallite" % fails)
sys.exit(1 if fails else 0)
