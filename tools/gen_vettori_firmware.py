#!/usr/bin/env python3
"""Genera i VETTORI DI PROVA del firmware V3 dal riferimento Python (tools/ble_bridge.py, tools/protocollo_immagini.py): il nucleo C++ (firmware/v3/src) deve
riprodurli byte per byte (firmware/v3/tests/test_conformance.cpp). Deterministico: tests/sim/test_vettori_firmware.py controlla che i file nel repository siano aggiornati.
  python3 tools/gen_vettori_firmware.py [cartella-di-uscita]      (di base firmware/v3/tests/vettori)"""
import os
import random
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ble_bridge as bb  # noqa: E402
import frame_mesh as fm  # noqa: E402
import limiti_chip as lc  # noqa: E402
import protocollo_immagini as pi  # noqa: E402
import sim_immagini as si  # noqa: E402

CALL = "IU5HJU"


class Traccia(bb.BleBridge):
    """Il ponte di riferimento che scrive in un file tutto quello che entra e che esce."""

    def __init__(self, righe, **kw):
        super().__init__(**kw)
        self.righe = righe
        righe.append(f"init call={self.call} chip={self.chip} rung={self.rung} mask={self.rung_mask} pos={1 if self.position else 0} ok={1 if self.radio_ok else 0} "
                     f"retx={','.join(str(x) for x in sorted(self.retx_plan)) or '-'}")

    def _notify(self, frame):
        if self.connected:
            self.righe.append("out " + bytes(frame).hex())
        super()._notify(frame)

    def on_command(self, b):
        if b and b[0] == bb.C_BEGIN:                      # il tempo di radio stimato, esatto, per il modello a tempo del C++
            try:
                h = bb.dec_begin(b)
                self.righe.append("dur " + repr(pi.estimate_seconds(h["size"], self.rung, self.chip)))
            except (bb.BadFrame, ValueError, IndexError):
                pass
        self.righe.append("cmd " + (bytes(b).hex() or "-"))
        super().on_command(b)

    def on_data(self, b):
        self.righe.append("data " + (bytes(b).hex() or "-"))
        super().on_data(b)

    def tick(self, dt):
        self.righe.append("tick " + repr(dt))
        super().tick(dt)

    def on_disconnect(self):
        self.righe.append("disc")
        super().on_disconnect()

    def on_connect(self):
        self.righe.append("conn")
        super().on_connect()

    def radio_received(self, obj, kind, data, from_call):
        import zlib
        self.righe.append(f"rx {obj} {kind} {zlib.crc32(data) & 0xFFFFFFFF} {from_call} {len(data)}")
        return super().radio_received(obj, kind, data, from_call)

    def fine(self):
        s = self.stats
        self.righe.append(f"stats bad={s['bad_frames']} dropped={s['dropped']} maxheld={s['max_held']} pulls={s['pulls']} repulls={s['repulls']} sent={s['blocks_sent']} stalled={s['stalled_s']!r}")


def payload(n, seed):
    r = random.Random(seed)
    return bytes(r.getrandbits(8) for _ in range(n))


def scenario_telefono(nome, righe, size, mtu=185, kind=bb.KIND_FILE, retx=(), drops=(), seconds=90, cancel_at=None, pos=True, radio_ok=True, chip="SX1278", rung=5, begin_extra=None):
    link = bb.BleLink(mtu=mtu)
    br = Traccia(righe, call=CALL, chip=chip, position={"loc": "JN53ab"} if pos else None, rung=rung, radio_ok=radio_ok, retx=retx)
    ph = bb.Phone(link, br)
    ph.hello()
    if not pos:
        pass
    ph.send(7, kind, payload(size, size), "IK5XYZ", "prova.bin", width=160, height=120, layer_ends=(size // 3 // 16 * 16, size * 2 // 3 // 16 * 16, size) if size >= 600 else ())
    if cancel_at is None:
        bb.run(link, br, ph, seconds, drops=drops)
    else:
        bb.run(link, br, ph, cancel_at)
        ph.cancel(7)
        bb.run(link, br, ph, 2)
    br.fine()


def _h(b):
    return bytes(b).hex() or "."


def resumen(d):
    """Riassunto canonico di un frame decodificato dal riferimento Python: il C++ deve stampare la stessa riga (tests/test_frames.cpp)."""
    if d is None:
        return "NONE"
    t = d["tipo"]
    s = f"{t} {d['sess']} {d['flags']} {d['len']}"
    pos = lambda: _h(d["pos_raw"]) if "pos_raw" in d else "-"     # noqa: E731
    opt = lambda: _h(d["opts_raw"]) if "opts_raw" in d else "-"   # noqa: E731
    if t == 0:
        s += f" {_h(d['call'].encode())} {1 if d['chip'] == 'SX1262' else 0} {d['rung_mask']} {d['max_frame']} {d['mem_kb']} {int(d['reply'])} {d.get('rssi', '-')} {d.get('snr', '-')} {pos()} {opt()}"
    elif t == 1:
        s += f" {d['rung']} {d['idx']} {d['count']}"
    elif t == 2:
        s += f" {d['rung']} {d['expected']} {d['received']} {d['rssi']} {d['snr']}"
    elif t == 3:
        s += f" {d['rung']} {d['k']} {d['repeat']}"
    elif t == 4:
        s += f" {d['rung']}"
    elif t == 5:
        s += f" {_h(d['call'].encode())} {d['objtype']} {d['size']} {d['piece']} {d['npieces']} {d['w']} {d['h']} {','.join(str(e) for e in d['layer_ends']) or '-'} {d['crc']} {pos()} {opt()}"
    elif t == 6:
        s += f" {d['layers']} {d['window']} {d['k']}"
    elif t == 7:
        s += f" {d['offset']} {d['widx']} {int(d['relayed'])} {d['hops']} {_h(d['payload'])}"
    elif t == 8:
        s += f" {d['base']} {d['bitmap']} {d['rssi']} {d['snr']} {d['loss_pct']} {d['layers_done']}"
    elif t == 10:
        s += f" {_h(d['call'].encode())} {d['layers']} {d['nbytes']} {d['crc']}"
    elif t == 11:
        s += f" {d['reason']}"
    return s


def genera_frames(out):
    """frames_enc.txt: ingressi e frame attesi di ogni codificatore; frames_dec.txt: frame (validi, sbagliati, mutati a caso) e il loro riassunto."""
    r = random.Random(2026)
    enc = []
    pos_l, pos_g = fm.pack_pos({"loc": "JN53ab"}), fm.pack_pos({"lat": 43.7696, "lon": 11.2558})
    opts = fm.pack_opts([fm.opt_revision(), (fm.OPT_PROFILES, bytes([1, 0b101])), (fm.OPT_ID32, (0x12345678).to_bytes(4, "big"))])
    ch = lambda b: b.hex() or "-"   # noqa: E731
    for sess in (0, 1, 0x1234, 65535):
        for call in ("IU5HJU", "I", "IZ5/ABC-1"):
            for chip in ("SX1278", "SX1262"):
                for reply, meas, pos, op in ((False, None, None, None), (True, (-100, 5), None, None), (True, (-128, 127), pos_l, None), (False, None, pos_g, opts), (True, (-30, -3), pos_l, opts)):
                    b = si.enc_hello(sess, call, chip, r.getrandbits(16), r.choice((64, 255)), r.getrandbits(16), reply=reply, rssi=None if meas is None else meas[0], snr=None if meas is None else meas[1],
                                     pos={"loc": "JN53ab"} if pos is pos_l else ({"lat": 43.7696, "lon": 11.2558} if pos is pos_g else None), opts=list(fm.unpack_opts(op).items()) if op else None)
                    d = si.decode(b)
                    enc.append(f"HELLO {sess} {call.encode().hex()} {1 if chip == 'SX1262' else 0} {d['rung_mask']} {d['max_frame']} {d['mem_kb']} {int(reply)} "
                               f"{'-' if meas is None else meas[0]} {'-' if meas is None else meas[1]} {ch(pos) if pos else '-'} {ch(op) if op else '-'} {b.hex()}")
    for sess in (0, 7, 65535):
        enc.append(f"PROBE {sess} 5 3 8 25 {si.enc_probe(sess, 5, 3, 8, 25).hex()}")
        enc.append(f"PROBE {sess} 14 0 255 0 {si.enc_probe(sess, 14, 0, 255, 0).hex()}")
        enc.append(f"PROBE_REPORT {sess} 5 8 7 -101 4 {si.enc_probe_report(sess, 5, 8, 7, -101, 4).hex()}")
        enc.append(f"PROBE_REPORT {sess} 10 8 0 -140 -25 {si.enc_probe_report(sess, 10, 8, 0, -140, -25).hex()}")      # -140 si limita a -128, come nel Python
        enc.append(f"MODE_SET {sess} 6 4 3 {si.enc_mode_set(sess, 6, 4, 3).hex()}")
        enc.append(f"MODE_ACK {sess} 14 {si.enc_mode_ack(sess, 14).hex()}")
        enc.append(f"ACCEPT {sess} 3 16 4 {si.enc_accept(sess, 3, 16, 4).hex()}")
        enc.append(f"ABORT {sess} 1 {si.enc_abort(sess, 1).hex()}")
        for call in ("IU5HJU", "IK5XYZ"):
            enc.append(f"DONE {sess} {call.encode().hex()} 3 9577 {0xDEADBEEF} {si.enc_done(sess, call, 3, 9577, 0xDEADBEEF).hex()}")
    for sess in (0, 9, 0xBEEF):
        for ends in ((), (174,), (174, 315, 598), tuple(range(1, 17))):
            for pos, op in ((None, None), (pos_l, None), (pos_g, opts)):
                b = si.enc_offer(sess, "IU5HJU", 2, 9577, 16, 599, 320, 240, list(ends), 0xCAFEBABE, pos=None if pos is None else fm.unpack_pos(pos), opts=list(fm.unpack_opts(op).items()) if op else None)
                enc.append(f"OFFER {sess} {'IU5HJU'.encode().hex()} 2 9577 16 599 320 240 {','.join(str(e) for e in ends) or '-'} {0xCAFEBABE} {ch(pos) if pos else '-'} {ch(op) if op else '-'} {b.hex()}")
        for off, fl, pl, wi in ((0, 0, b"x" * 16, 0), (4095, si.F_LAST_WINDOW | si.F_LAYER_END, b"\x00" * 48, 15), (300, si.F_RETX | (3 << 5) | fm.F_RELAYED, bytes(range(32)), 7), (1, 0, b"", 1)):
            enc.append(f"DATA {sess} {off} {fl} {ch(pl)} {wi} {si.enc_data(sess, off, pl, fl, widx=wi).hex()}")
        for base, bm, rssi, snr, loss, lay, fl in ((0, 0, -100, 5, 0, 0, 0), (65535, (1 << 64) - 1, -128, 127, 100, 3, si.F_LAST_WINDOW), (12, 0xABCDEF0123456789, -77, -9, 37, 2, 0)):
            enc.append(f"STATUS {sess} {base} {bm} {rssi} {snr} {loss} {lay} {fl} {si.enc_status(sess, base, bm, rssi, snr, loss, lay, fl).hex()}")
    with open(os.path.join(out, "frames_enc.txt"), "w") as f:
        f.write("\n".join(enc) + "\n")
    # decodifica: i frame buoni, quelli troncati a ogni lunghezza, e 8000 mutazioni casuali
    buoni = [bytes.fromhex(e.split()[-1]) for e in enc]
    dec = []
    seen = set()

    def aggiungi(b):
        if b in seen:
            return
        seen.add(b)
        dec.append(f"{b.hex() or '-'} {resumen(si.decode(b))}")
    for b in buoni:
        aggiungi(b)
        for cut in range(0, len(b)):
            aggiungi(b[:cut])
    for _ in range(8000):
        b = bytearray(r.choice(buoni))
        for _ in range(r.randrange(1, 4)):
            k = r.randrange(5)
            if k == 0 and b:
                b[r.randrange(len(b))] = r.getrandbits(8)
            elif k == 1 and b:
                b[r.randrange(len(b))] ^= 1 << r.randrange(8)
            elif k == 2:
                b = b[:r.randrange(len(b) + 1)]
            elif k == 3:
                b += bytes(r.getrandbits(8) for _ in range(r.randrange(1, 6)))
            elif k == 4 and len(b) > 4:
                b[0] = (b[0] & 0xF0) | r.randrange(16)
        aggiungi(bytes(b))
    for _ in range(1500):
        aggiungi(bytes(r.getrandbits(8) for _ in range(r.randrange(0, 40))))
    with open(os.path.join(out, "frames_dec.txt"), "w") as f:
        f.write("\n".join(dec) + "\n")
    # maschere dei gradini (limiti dei chip dai datasheet)
    righe = []
    for chip in ("SX1278", "SX1262"):
        for tcxo in (0, 1):
            for khz in (144900, 150000, 400000, 410000, 430000, 433475, 433700, 433850, 433955, 440000, 525000, 868000, 960000):
                righe.append(f"mask {chip} {tcxo} {khz} {lc.rung_mask(chip, bool(tcxo), khz)}")
    for rid in range(len(pi.RUNGS)):
        for chip in ("SX1278", "SX1262"):
            for ppm in (0.5, 2.0, 2.5, 4.4, 4.6, 9.0, 10.0, 17.9, 18.1, 36.0, 49.0, 51.0):
                righe.append(f"rung {rid} {chip} 433475 {ppm!r} {int(lc.rung_support(rid, chip, 433475, ppm)[0])}")
    for ca in ("SX1278", "SX1262"):
        for cb in ("SX1278", "SX1262"):
            for ta in (0, 1):
                for tb in (0, 1):
                    ma, mb = lc.rung_mask(ca, bool(ta)), lc.rung_mask(cb, bool(tb))
                    righe.append(f"common {ca} {ma} {cb} {mb} {lc.common_mask(ca, ma, cb, mb)}")
    with open(os.path.join(out, "limits.txt"), "w") as f:
        f.write("\n".join(righe) + "\n")
    return ["frames_enc", "frames_dec", "limits"]


def genera_mesh(out):
    """mesh.txt: frame del GRUPPO (GRUPPO, HAVE, GRAFO, BEACON), nominativo compatto, assegnazione dei blocchi, scelta della modalita' e decisione dal grafo di ascolto
    (porta in C++ di tools/frame_mesh.py e tools/grafo_ascolto.py: firmware/v3/src/mesh_group.h)."""
    import grafo_ascolto as ga
    import frame_mesh as fmesh
    r = random.Random(20261201)
    L = []
    chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/-"
    calls = ["IU5HJU", "IK5XYZ", "I", "IZ5/ABC-", "A1B2C3D4", "9", "W1AW"] + ["".join(r.choice(chars) for _ in range(r.randint(1, 8))) for _ in range(20)]
    for c in calls:
        L.append(f"CALL {c} {fmesh.pack_call(c).hex()}")
        L.append(f"CALL {c.lower()} {fmesh.pack_call(c).hex()}")
    for bad in ("", "ABCDEFGHI", "AB.CD", "IU5@HJ", "é"):
        L.append(f"CALL {bad or '_'} -")
    for hx in ("000000000000", "ffffffffffff", "0f0000000000", "fc0000000000", "5555aaaa5555", "081020408102"):
        try:
            u = fmesh.unpack_call(bytes.fromhex(hx))
            L.append(f"UNPACK {hx} {u or '_'}")
        except ValueError:
            L.append(f"UNPACK {hx} -")
    for _ in range(40):
        b = bytes(r.getrandbits(8) for _ in range(6))
        try:
            u = fmesh.unpack_call(b)
            L.append(f"UNPACK {b.hex()} {u or '_'}")
        except ValueError:
            L.append(f"UNPACK {b.hex()} -")
    for x in (0, 1, 2, 0xFFFFFFFF, 0x12345678, 0xDEADBEEF) + tuple(r.getrandbits(32) for _ in range(10)):
        L.append(f"FMIX {x} {fmesh.fmix32(x)}")
    for c in calls[:8]:
        for rnd in (0, 1, 2, 255):
            for n in (1, 4, 8):
                L.append(f"SLOT {c} {rnd} {n} {fmesh.slot_of(c, rnd, n)}")
    for na in (1, 2, 3, 4, 5, 8):
        for p in range(0, 40):
            L.append(f"OWNER {na} {p} {fmesh.piece_owner(p, na)}")
    for na in range(0, 7):
        for cov in (0, 1):
            L.append(f"MODE {na} {cov} {fmesh.scegli_modalita(na, bool(cov))}")
    for c in calls[:6]:
        L.append(f"BEACON {c} {fmesh.enc_beacon(c).hex()}")
    # frame GRUPPO
    for i in range(30):
        n = r.randint(0, 8)
        mem = [(r.choice(calls), r.choice([fmesh.ADMIT, fmesh.EXCLUDE, fmesh.RESERVE]), r.randrange(64)) for _ in range(n)]
        mem = [(c.upper(), st, t) for c, st, t in mem]
        obj, code, rung, k, sym, seed, start = r.getrandbits(32), r.choice([1, 2]), r.randrange(15), r.getrandbits(16), r.randrange(1, 256), r.getrandbits(16), r.getrandbits(32)
        mode, guard, rev = r.choice([0, 1]), r.randrange(0, 2551), r.randrange(256)
        fr = fmesh.enc_group(obj, code, rung, k, sym, seed, start, mem, mode, guard, rev)
        L.append(f"GROUP {fmesh.short_id(obj)} {code} {rung} {k} {sym} {seed} {start} {mode} {guard} {rev} {n} " + " ".join(f"{c}:{st}:{t}" for c, st, t in mem) + f" = {fr.hex()}")
    # frame HAVE e GRAFO
    for i in range(30):
        obj, rev, base, bm, rssi, snr, loss = r.getrandbits(32), r.randrange(256), r.getrandbits(16), r.getrandbits(64), r.randint(-140, 10), r.randint(-25, 20), r.randint(0, 120)
        fr = fmesh.enc_have(obj, rev, base, bm, rssi, snr, loss)
        L.append(f"HAVE {fmesh.short_id(obj)} {rev} {base} {bm} {max(-128, min(127, rssi))} {max(-128, min(127, snr))} {min(100, loss)} = {fr.hex()}")
    for i in range(30):
        n = r.choice([0, 1, 3, 8, 20, 66])
        ent = [(r.choice([0, 1, 2, 3, 7, 63, 254, 255]), r.randint(-140, 0), r.randint(-25, 15)) for _ in range(n)]
        obj, rev = r.getrandbits(32), r.randrange(256)
        fr = fmesh.enc_grafo(obj, rev, ent)
        L.append(f"GRAFO {fmesh.short_id(obj)} {rev} {n} " + " ".join(f"{p}:{max(-128, min(127, a))}:{max(-128, min(127, b))}" for p, a, b in ent) + f" = {fr.hex()}")
    # decodifica: frame validi, troncati, con byte in piu' e mutati a caso (accettati o scartati come il riferimento)
    base_frames = [fmesh.enc_beacon("IU5HJU"), fmesh.enc_have(7, 1, 2, 0xF0, -100, 3, 4), fmesh.enc_grafo(9, 1, [(0, -100, 3), (254, -90, 8)]),
                   fmesh.enc_group(5, 1, 6, 128, 16, 1, 1795000000, [("IK5XYZ", 0, 0), ("IZ5AAA", 0, 1), ("IW5BBB", 2, 2)], 1, 250, 3)]
    for fr in base_frames:
        cand = [fr, fr + b"\x00", fr[:-1], fr[:3], fr[:2]]
        for _ in range(40):
            b = bytearray(fr)
            for _ in range(r.randint(1, 3)):
                b[r.randrange(len(b))] = r.getrandbits(8)
            cand.append(bytes(b))
            cand.append(bytes(b)[:r.randrange(1, len(b) + 1)])
        for c in cand:
            L.append("DEC " + c.hex() + " " + _mesh_summary(fmesh.decode(c)))
    # HAVE pack / unpack
    for i in range(40):
        nb = r.randint(1, 120)
        owner_mod = r.randint(1, 4)
        off = r.randrange(owner_mod)
        mine = [1 if b % owner_mod == off else 0 for b in range(nb)]
        held = [1 if (r.random() < 0.6 or (mine[b] and r.random() < 0.3)) else 0 for b in range(nb)]
        base, bm = fmesh.have_pack({b for b in range(nb) if held[b]}, lambda b, mine=mine: bool(mine[b]), nb)
        u1 = fmesh.have_unpack(base, bm, nb, lambda b, mine=mine: bool(mine[b]))
        u2 = fmesh.have_unpack(base, bm, nb)
        L.append(f"HPACK {nb} {''.join(map(str, held))} {''.join(map(str, mine))} {base} {bm} {''.join('1' if b in u1 else '0' for b in range(nb))} {''.join('1' if b in u2 else '0' for b in range(nb))}")
    # decisione dal grafo di ascolto
    rungs_sets = [[9], [9, 10], [9, 10, 6, 5], [10, 11, 12], [3, 4, 5, 6, 7, 8, 9, 10]]
    for i in range(120):
        m = r.randint(1, 8)
        g = ga.Graph(m)
        marg = r.uniform(2.0, 14.0)
        for j in range(m):
            if r.random() < 0.9:
                g.set_margin(j, ga.Graph.SENDER, marg + r.uniform(-4, 4), 9)
            if r.random() < 0.9:
                g.set_margin(ga.Graph.DEST, j, marg + r.uniform(-4, 4), 9)
            for b in range(m):
                if b != j and r.random() < r.choice([0.1, 0.4, 0.8]):
                    g.set_margin(j, b, r.uniform(-4, marg + 3), 9)
        rs = r.choice(rungs_sets)
        cq = r.random() < 0.2
        d = ga.decidi(g, rs, cq=cq)
        edges = ";".join(f"{(l if l < 200 else (8 if l == 254 else 9))}:{(t if t < 200 else (8 if t == 254 else 9))}:{v!r}" for (l, t), v in sorted(g.snr.items()))
        code = {"nessun gradino": 0, "meno di": 1, "si coprono": 2, "gruppi senza": 3}
        reason = next(v for k, v in code.items() if k in d["reason"])
        grp = ",".join(str(d["groups"].get(j, -1)) for j in range(8))
        L.append(f"DECIDI {m} {','.join(map(str, rs))} {int(cq)} {edges or '_'} = {d['rung'] if d['rung'] is not None else -1} {d['mode']} {reason} {','.join(map(str, d['admit'])) or '_'} {','.join(map(str, d['reserve'])) or '_'} {grp} {len(d['covered'])}")
    for m in (1, 2, 3, 4, 6, 8):
        L.append(f"LISTEN {m} {ga.costo_ascolto(m)!r}")
    with open(os.path.join(out, "mesh.txt"), "w") as f:
        f.write("\n".join(L) + "\n")


def genera_rxgruppo(out):
    """rxgruppo.txt: il RICEVITORE con l'invio indirizzato e il CQ di gruppo (opzioni 5, 6 e 7): per ogni passo il tipo del frame di risposta e lo slot, come il riferimento Python
    (tools/img_proto.py: Receiver). Porta in C++ in firmware/v3/src/img_proto.h."""
    import frame_mesh as fmesh
    import img_proto as ipr
    r = random.Random(20261202)
    me, others = "IZ5FSN", ["IK5XYZ", "IW5ABC", "IU5HJU"]
    L = []
    for sid in range(120):
        accept = r.random() > 0.15
        maxb = r.choice([None, None, 500, 5000])
        rx = ipr.Receiver(me, "SX1278", False, 16, "hello", accept=accept, max_bytes=maxb)
        L.append(f"RXNEW {sid} {me} {int(accept)} {maxb if maxb is not None else '-'}")
        t = 0.0
        for step in range(r.randint(4, 12)):
            sess = r.choice([10, 11, 12])
            op = r.choice(["hello", "hello_cq", "hello_cq", "offer", "offer_grp", "offer_grp", "mode", "probe", "data", "done", "hello_cq_known", "offer_rel", "offer_rel"])
            dest = r.choice([None, None, me, me.lower(), "CQ", "cq"] + others)
            rung = r.choice([6, 10, 10, 10])
            if op == "hello":
                opts = [fmesh.opt_dest(dest)] if dest else None
                fr = si.enc_hello(sess, "IU5HJU", "SX1278", 0x7FFF, 255, 100, opts=opts)
            elif op in ("hello_cq", "hello_cq_known"):
                opts = [fmesh.opt_dest("CQ"), fmesh.opt_slots(r.choice([4, 8]), r.randrange(0, 6))]
                if op == "hello_cq_known":
                    opts.append(fmesh.opt_group(r.sample(others + [me], r.randint(1, 3))))
                fr = si.enc_hello(sess, "IU5HJU", "SX1278", 0x7FFF, 255, 100, opts=opts)
            elif op in ("offer", "offer_grp"):
                size = r.choice([1000, 3000])
                opts = [fmesh.opt_dest(dest if dest else "CQ")] if r.random() < 0.7 else []
                if op == "offer_grp":
                    opts = [fmesh.opt_dest("CQ"), fmesh.opt_group(r.sample(others + [me], r.randint(1, 4)))]
                fr = si.enc_offer(sess, "IU5HJU", 0, size, 16, (size + 15) // 16, 0, 0, [(size + 15) // 16], 0x1234, opts=opts or None)
            elif op == "offer_rel":                              # OFFER per un altro destinatario con elenco e ruoli (ripetitori, 01/12/2026)
                calls = r.sample(others + [me], r.randint(1, 4))
                roles = [r.choice([0, 1]) for _ in calls]
                fr = si.enc_offer(sess, "IU5HJU", 0, 1000, 16, 63, 0, 0, [63], 0x1234, opts=[fmesh.opt_dest("IK5DST"), fmesh.opt_group(calls), fmesh.opt_role(roles)])
            elif op == "mode":
                fr = si.enc_mode_set(sess, 6, 4, 0)
            elif op == "probe":
                fr = si.enc_probe(sess, 6, 0, 8)
            elif op == "data":
                fr = si.enc_data(sess, 0, bytes(range(32)), 0, 0)
            else:
                fr = si.enc_done(sess, "IU5HJU", 1, 1000, 0x1234)
            rep = rx.on_frame(si.decode(fr), -100.0, 5.0, t, rung, False)
            t += 1.0
            rt = si.decode(rep.frame)["tipo"] if rep.frame else None
            sl = rx.reply_slot()
            L.append(f"RXSTEP {sid} {rung} {fr.hex()} = {rt if rt is not None else '-'} {sl if sl is not None else '-'}")
    with open(os.path.join(out, "rxgruppo.txt"), "w") as f:
        f.write("\n".join(L) + "\n")


def genera_gruppo_tx(out):
    """gruppotx.txt: le DECISIONI del mittente del CQ di gruppo (media ponderata, unione degli STATUS, stazioni da ritentare) dal riferimento Python (tools/img_proto.py: Sender).
    Porta in C++ in firmware/v3/src/group_tx.h."""
    import img_proto as ipr
    import protocollo_immagini as pim
    r = random.Random(20261203)
    L = []
    def mk(group=4, size=3000):
        return ipr.Sender(1, "IU5HJU", "SX1278", False, bytes(size), [size], 600.0, 16, group=group)
    for sid in range(150):
        n = r.randint(1, 8)
        s = mk()
        s.rung = 10
        heard = []
        for _ in range(n):
            if r.random() < 0.3:
                heard.append(dict(rssi=-128, snr=r.uniform(-18.0, 3.0)))
            else:
                heard.append(dict(rssi=r.uniform(-126.0, -85.0), snr=r.uniform(-10.0, 12.0)))
        allowed = sorted(r.sample(range(len(pim.RUNGS)), r.randint(1, 6)))
        lv = [s.lvl(h) for h in heard]
        inside, chosen = s.weighted_split(heard, allowed)
        mask = "".join("1" if h in inside else "0" for h in heard)
        L.append(f"WSPLIT {sid} {n} {' '.join('%.17g' % x for x in lv)} A {len(allowed)} {' '.join(map(str, allowed))} = {chosen if chosen is not None else -1} {mask}")
    for sid in range(60):
        npieces = r.randint(1, 300)
        size = npieces * pim.PIECE
        s = mk(size=size)
        n = r.randint(1, 8)
        k = r.choice([1, 2, 4, 6, 8, 10])
        s.members = [dict(call=f"M{i}", alive=True, silent=0, acked=[False] * s.npieces) for i in range(n)]
        for i in range(n):
            if r.random() < 0.2:
                s.members[i]["alive"] = False
        L.append(f"MNEW {sid} {s.npieces} {n} {k} {''.join('1' if m['alive'] else '0' for m in s.members)}")
        for step in range(r.randint(1, 8)):
            slots = {}
            for i in range(n):
                if r.random() < 0.7:
                    base = r.randint(0, s.npieces)
                    bm = 0
                    for b in range(64):
                        if r.random() < 0.3:
                            bm |= 1 << (63 - b)
                    slots[i] = dict(base=base, bitmap=bm, rssi=-100, snr=0, loss_pct=0, layers_done=1)
            if not slots:
                continue
            m = s.merge_status(slots, k)
            ent = " ".join("%d:%d:%016x" % (i, st["base"], st["bitmap"]) for i, st in sorted(slots.items()))
            L.append(f"MSTEP {sid} {ent} = {m['base']} {m['bitmap']:016x}")
    for sid in range(120):
        s = mk()
        n_out, n_mem = r.randint(0, 4), r.randint(0, 6)
        items = []
        s.outside, s.members, s.cover, s.done_got = [], [], {}, set()
        for i in range(n_out):
            c = f"O{i}"
            s.outside.append(c)
            lv = r.choice([None, round(r.uniform(-130, -80), 1), -100.0])
            if lv is not None: s.cover[c] = lv
            items.append((c, lv))
        for i in range(n_mem):
            c = f"M{i}"
            alive, done = r.random() < 0.8, r.random() < 0.5
            s.members.append(dict(call=c, alive=alive, silent=0, acked=[]))
            if done: s.done_got.add(i)
            lv = r.choice([None, round(r.uniform(-130, -80), 1), -100.0])
            if lv is not None: s.cover[c] = lv
            if not (alive and done):
                items.append((c, lv))
        t = [c for c, _ in s.retry_targets()]
        L.append(f"RETRY {sid} {len(items)} {' '.join(c + ':' + ('-' if lv is None else '%.17g' % lv) for c, lv in items) or '-'} = {' '.join(str([c for c, _ in items].index(x)) for x in t) or '-'}")
    with open(os.path.join(out, "gruppotx.txt"), "w") as f:
        f.write("\n".join(L) + "\n")


def genera_pingpong(out):
    """pingpong.txt: le decisioni di uno slot del ping-pong (tools/pingpong.py) su stati a caso. Porta in C++ in firmware/v3/src/pingpong.h."""
    import pingpong as pp
    r = random.Random(20261204)
    L = []
    def hexmask(sset, K):
        return "%x" % sum(1 << p for p in sset if p < K)
    for sid in range(400):
        K = r.randint(1, 60)
        m = r.randint(1, 6)
        group = [r.choice([0, 1]) if r.random() < 0.3 else j % 2 for j in range(m)]
        alive = [j for j in range(m) if r.random() < 0.85] or [0]
        s_know = [{p for p in range(K) if r.random() < 0.3} for _ in range(m)]
        held = [{p for p in range(K) if r.random() < 0.5} for _ in range(m)]
        r_know = {p for p in range(K) if r.random() < 0.2}
        owner = pp.owners_dyn(K, alive, group, s_know) if r.random() < 0.7 else [r.randrange(-1, m) for _ in range(K)]
        sent_s = {(p, owner[p]) for p in range(K) if r.random() < 0.2}
        sent_r = {(p, r.randrange(m)) for p in range(K) if r.random() < 0.2}
        rr = [r.randrange(0, 4), r.randrange(0, 4)]
        overlap = r.random() < 0.6
        slot = r.randrange(0, 16)
        L.append("PPNEW %d %d %d %s %s %s %s" % (sid, K, m, "".join(map(str, group)), "".join("1" if j in alive else "0" for j in range(m)), ",".join(map(str, owner)), hexmask(r_know, K)))
        L.append("PPSET %d %s | %s | %s | %s" % (sid, " ".join(hexmask(x, K) for x in s_know), " ".join(hexmask(x, K) for x in held), ",".join("%d:%d" % pj for pj in sorted(sent_s)) or "-", ",".join("%d:%d" % pj for pj in sorted(sent_r)) or "-"))
        p_s, tx, rr2 = pp.select_slot(K, owner, group, alive, s_know, r_know, held, sent_s, sent_r, rr, overlap, slot)
        L.append("PPSEL %d %d %d %d %d = %d %d %d %d %d" % (sid, rr[0], rr[1], int(overlap), slot, -1 if p_s is None else p_s, -1 if tx is None else tx[0], -1 if tx is None else tx[1], rr2[0], rr2[1]))
        if r.random() < 0.5:
            sk = [set(x) for x in s_know]
            o2 = pp.owners_dyn(K, alive, group, sk)
            L.append("PPOWN %d = %s" % (sid, ",".join(map(str, o2))))
    with open(os.path.join(out, "pingpong.txt"), "w") as f:
        f.write("\n".join(L) + "\n")


def genera_beacon(out):
    """beacon.txt: BEACON con l'ora (16 byte) e la regola di adozione e propagazione dell'ora (tools/beacon_time.py). Porta in C++ in firmware/v3/src/beacon_time.h e mesh_group.h."""
    import beacon_time as bt
    import frame_mesh as fmesh
    r = random.Random(20261205)
    L = []
    calls = ["IU5HJU", "IK5XYZ", "IZ5FSN", "A", "IW5ABC/P"[:8], "I0ABC"]
    for i in range(80):
        c = r.choice(calls)
        if r.random() < 0.2:
            L.append("BCNENC %d %s - - - = %s" % (i, c, fmesh.enc_beacon(c).hex()))
        else:
            utc, sg, hp = r.randrange(1_700_000_000_000, 2_000_000_000_000), r.choice([1, 5, 25, 300, 1000, 65535]), r.choice([0, 1, 3, 4, 255])
            L.append("BCNENC %d %s %d %d %d = %s" % (i, c, utc, sg, hp, fmesh.enc_beacon(c, utc, sg, hp).hex()))
    for i in range(40):                                      # BEACON da 18 byte: annuncio della finestra dati (05/12/2026)
        c = r.choice(calls)
        utc, sg, hp = r.randrange(1_700_000_000_000, 2_000_000_000_000), r.choice([1, 5, 25, 300, 1000, 65535]), r.choice([0, 1, 3, 4, 255])
        wi, wl = r.choice([0, 1, 10, 59, 60, 254, 255]), r.choice([0, 5, 10, 20, 255])
        L.append("BCNWIN %d %s %d %d %d %d %d = %s" % (i, c, utc, sg, hp, wi, wl, fmesh.enc_beacon(c, utc, sg, hp, wi, wl).hex()))
    for sid in range(60):
        L.append("CLKNEW %d" % sid)
        clk = bt.Clock()
        now = r.randrange(0, 1_000_000)
        for step in range(r.randint(4, 14)):
            now += r.choice([1, 100, 5000, 60000, 600000])
            op = r.choice(["set", "set", "bcn", "bcn", "bcn", "tx"])
            if op == "set":
                src = r.choice([bt.SRC_PHONE, bt.SRC_PHONE_GPS, bt.SRC_BOARD_GPS])
                utc = r.randrange(1_700_000_000_000, 2_000_000_000_000)
                sg = r.choice([5, 50, 100, 300, 2000, 700000])
                hp = r.choice([0, 0, 1, 2])
                ad = clk.set(utc, src, sg, now, hp)
                L.append("CLKSET %d %d %d %d %d %d = %d" % (sid, src, utc, sg, now, hp, int(ad)))
            elif op == "bcn":
                utc = (clk.utc_ms(now) if clk.valid and r.random() < 0.6 else r.randrange(1_700_000_000_000, 2_000_000_000_000))
                raw = fmesh.enc_beacon("IU5HJU", utc, r.choice([1, 5, 20, 80, 400, 3000]), r.choice([0, 0, 1, 2, 3, 4]))
                d = fmesh.decode(raw)
                air = r.choice([120.5, 400.25, 913.7])
                ad = bt.on_beacon(clk, d, air, now)
                L.append("CLKBCN %d %s %.17g %d = %d" % (sid, raw.hex(), air, now, int(ad)))
            else:
                t = bt.beacon_time(clk, now)
                L.append("CLKTX %d %d = %s" % (sid, now, "-" if t is None else "%d %d %d" % t))
            L.append("CLKPROBE %d %d = %d %d %d %d" % (sid, now, int(clk.valid), clk.utc_ms(now), clk.sigma_now(now) if clk.valid else 0, clk.hops if clk.valid else 0))
    with open(os.path.join(out, "beacon.txt"), "w") as f:
        f.write("\n".join(L) + "\n")


def genera_testo(out):
    """testoframe.txt: il frame TESTO (14/12), la validita' del testo, i cinque testi predeterminati e lo scarto della seconda copia (tools/testi.py). Porta in C++ in firmware/v3/src/texts.h e mesh_group.h."""
    import frame_mesh as fmesh
    import testi as tt
    r = random.Random(20261206)
    L = []
    alphabet = [chr(c) for c in range(0x20, 0x7F)] + ["{", "}", "\x07", "\xe0", "\n"]
    def rnd_text(n=None):
        n = n if n is not None else r.choice([1, 5, 20, 80, 149, 150, 151, 0])
        return "".join(r.choice(alphabet) for _ in range(n))
    for i in range(60):
        t = r.choice(["Arrivo tra 10 minuti", "OK", "x" * 150, "Sono in QRV su 433.700"]) if r.random() < 0.6 else rnd_text()
        L.append("TXVAL %d %s = %d" % (i, t.encode("latin-1").hex() or "-", int(fmesh.valid_text(t))))
    for i in range(70):
        t = "".join(r.choice(alphabet[:95]).replace("{", "(").replace("}", ")") for _ in range(r.choice([1, 10, 60, 150])))
        call = r.choice(["IU5HJU", "IK5XYZ", "A", "I0ABC"])
        pos = {"loc": r.choice(["JN53ml", "JN54aa"])} if r.random() < 0.5 else {"lat": r.uniform(-80, 80), "lon": r.uniform(-170, 170)}
        ident = r.randrange(256)
        raw = fmesh.enc_testo(call, pos, ident, t)
        L.append("TXENC %d %s %s %d %s = %s" % (i, call, fmesh.pack_pos(pos).hex(), ident, t.encode("ascii").hex(), raw.hex()))
        for k in range(3):                                      # decodifica del frame giusto e di frame rovinati
            b = bytearray(raw)
            if k == 1 and len(b) > 3:
                b = b[:r.randrange(2, len(b))]
            elif k == 2:
                b[r.randrange(0, len(b))] ^= 1 << r.randrange(8)
            d = fmesh.decode(bytes(b))
            if d and d.get("nome") == "TESTO":
                L.append("TXDEC %d.%d %s = 1 %d %s" % (i, k, bytes(b).hex(), d["ident"], d["text"].encode("ascii").hex()))
            else:
                L.append("TXDEC %d.%d %s = 0" % (i, k, bytes(b).hex()))
    for sid in range(40):
        d = tt.TextDedupe()
        L.append("DDNEW %d" % sid)
        now = 0.0
        for step in range(r.randint(3, 16)):
            now += r.choice([0.5, 1.0, 5.0, 30.0, 61.0])
            call = r.choice(["IU5HJU", "iu5hju", "IK5XYZ"])
            ident = r.choice([1, 2, 3])
            L.append("DDSEEN %d %s %d %.17g = %d" % (sid, call, ident, now, int(d.is_copy(call, ident, now))))
    with open(os.path.join(out, "testoframe.txt"), "w") as f:
        f.write("\n".join(L) + "\n")


def genera_msg(out):
    """msgframe.txt: i frame MSG (14/15) e MSG_ACK (14/16), la validita' del testo UTF-8 (STUDIO del 22/12/2026, docs/messaggi-testo-v3.md). Porta in C++ in firmware/v3/src/mesh_group.h."""
    import frame_mesh as fmesh
    r = random.Random(20261222)
    L = []
    pool = [chr(c) for c in range(0x20, 0x7F)] + ["\xe0", "\xe8", "\xe9", "\xf9", "\u20ac", "\U0001F600", "\n", "\x07", "\x7f", "\x85", "\t"]
    def rnd_bytes():
        k = r.random()
        if k < 0.25:                                                                       # UTF-8 malformato di proposito
            return bytes(r.choice([[0xC0, 0x80], [0xE0, 0x80, 0x80], [0xED, 0xA0, 0x80], [0xF4, 0x90, 0x80, 0x80], [0xC3], [0xE2, 0x82], [0x80], [0xFF], [0xF0, 0x9F, 0x98]]))
        n = r.choice([1, 2, 10, 60, 139, 140, 141, 0])
        t = "".join(r.choice(pool) for _ in range(n))
        return t.encode("utf-8")
    for i in range(120):
        b = rnd_bytes()
        L.append("MSGVAL %d %s = %d" % (i, b.hex() or "-", int(fmesh.valid_msg_bytes(b))))
    calls = ["IU5HJU", "IK5XYZ", "A", "I0ABC/P", "IU5SEK/N"]
    for i in range(110):
        frm, to = r.choice(calls), r.choice(calls + ["CQ", "CQ"])
        pos = {"loc": r.choice(["JN53ml", "JN54aa"])} if r.random() < 0.5 else {"lat": r.uniform(-80, 80), "lon": r.uniform(-170, 170)}
        ident = r.randrange(256)
        t = "".join(r.choice(pool[:95] + pool[95:100] + ["\n"]) for _ in range(r.choice([1, 8, 40, 100, 140])))
        while len(t.encode("utf-8")) > 140:
            t = t[:-1]
        ack = r.random() < 0.5
        rung = r.choice(["R5", "R10", "R11"])
        via = r.choice(calls) if r.random() < 0.3 else None
        mc = r.random() < 0.3                                                           # modo compatibile MeshCom: ASCII, 150 caratteri, senza graffe
        if mc and r.random() < 0.6:
            t = "".join(r.choice(pool[:95]).replace("{", "(").replace("}", ")") for _ in range(r.choice([1, 20, 149, 150, 151])))
        try:
            raw = fmesh.enc_msg(frm, to, pos, ident, t, ack=ack, rung=rung, via=via, meshcom=mc)
        except ValueError:
            L.append("MSGENC %d %s %s %s %d %d %s %s %d %s = -" % (i, frm, to, fmesh.pack_pos(pos).hex(), ident, int(ack), rung, via or "-", int(mc), t.encode("utf-8").hex()))
            continue
        L.append("MSGENC %d %s %s %s %d %d %s %s %d %s = %s" % (i, frm, to, fmesh.pack_pos(pos).hex(), ident, int(ack), rung, via or "-", int(mc), t.encode("utf-8").hex(), raw.hex()))
        for k in range(4):
            b = bytearray(raw)
            if k == 1 and len(b) > 3:
                b = b[:r.randrange(2, len(b))]
            elif k == 2:
                b[r.randrange(0, len(b))] ^= 1 << r.randrange(8)
            elif k == 3:
                b[22] ^= 1 << r.randrange(8)                                              # flag: bit di riserva, gradino 3, via senza nodo, MeshCom con testo non ASCII...
            d = fmesh.decode(bytes(b))
            if d and d.get("nome") == "MSG":
                L.append("MSGDEC %d.%d %s = 1 %s %s %d %d %s %s %d %s" % (i, k, bytes(b).hex(), d["frm"], d["to"], d["ident"], int(d["ack"]), d["rung"], d["via"] or "-", int(d["meshcom"]), d["text"].encode("utf-8").hex()))
            else:
                L.append("MSGDEC %d.%d %s = 0" % (i, k, bytes(b).hex()))
    for i in range(60):
        frm, to = r.choice(calls), r.choice(calls)
        ident, heard, rssi, snr = r.randrange(256), r.randrange(1, 8), r.randrange(-128, 128), r.randrange(-128, 128)
        raw = fmesh.enc_msg_ack(frm, to, ident, heard, rssi, snr)
        L.append("ACKENC %d %s %s %d %d %d %d = %s" % (i, frm, to, ident, heard, rssi, snr, raw.hex()))
        for k in range(3):
            b = bytearray(raw)
            if k == 1:
                b = b[:r.randrange(2, len(b))]
            elif k == 2:
                b[r.randrange(0, len(b))] ^= 1 << r.randrange(8)
            d = fmesh.decode(bytes(b))
            if d and d.get("nome") == "MSG_ACK":
                L.append("ACKDEC %d.%d %s = 1 %s %s %d %d %d %d" % (i, k, bytes(b).hex(), d["frm"], d["to"], d["ident"], d["heard"], d["rssi"], d["snr"]))
            else:
                L.append("ACKDEC %d.%d %s = 0" % (i, k, bytes(b).hex()))
    with open(os.path.join(out, "msgframe.txt"), "w") as f:
        f.write("\n".join(L) + "\n")


def genera_voce_diretta(out):
    """vocediretta.txt: frame VOCE (14/13) e VOCE_SESS (14/14), impacchettamento del 700C, scelta del modo (tools/voce_diretta.py, tools/frame_mesh.py). Porta in C++ in firmware/v3/src/voice_direct.h."""
    import frame_mesh as fmesh
    import voce_diretta as vd
    r = random.Random(20261205)
    L = []
    calls = ["IU5HJU", "IK5PWR", "A", "I0ABC/P", "IZ5-FSN"]
    def rnd_pos():
        return {"loc": r.choice(["JN53ml", "JN54aa"])} if r.random() < 0.5 else {"lat": r.uniform(-80, 80), "lon": r.uniform(-170, 170)}
    for i in range(80):
        mode = r.randrange(0, 3)
        n = vd.MODI[mode][4]
        audio = bytes(r.randrange(256) for _ in range(n))
        start, last = r.random() < 0.5, r.random() < 0.3
        seq = r.randrange(256)
        call = r.choice(calls)
        pos = rnd_pos()
        rssi, snr = r.randrange(-128, 0), r.randrange(-20, 15)
        loss, prop, heard = r.randrange(0, 101), r.randrange(0, 3), r.randrange(256)
        raw = fmesh.enc_voce(mode, seq, audio, start=start, last=last, call=call if start else None, pos=pos if start else None, rssi=rssi, snr=snr, loss_pct=loss, proposed=prop, heard=heard)
        L.append("VENC %d %d %d %d %d %s %s %d %d %d %d %d %s = %s" % (i, mode, seq, int(start), int(last), call, fmesh.pack_pos(pos).hex(), rssi, snr, loss, prop, heard, audio.hex(), raw.hex()))
        for k in range(4):
            b = bytearray(raw)
            if k == 1 and len(b) > 3:
                b = b[:r.randrange(2, len(b))]
            elif k == 2:
                b[r.randrange(0, len(b))] ^= 1 << r.randrange(8)
            elif k == 3:
                b[2] |= 0xE0
            d = fmesh.decode(bytes(b))
            if d and d.get("nome") == "VOCE":
                if d["start"]:
                    L.append("VDEC %d.%d %s = 1 %d %d %d %d %s %s %d %d %d %d %d %s" % (i, k, bytes(b).hex(), int(d["start"]), int(d["last"]), d["mode"], d["seq"], d["call"], fmesh.pack_pos(d["pos"]).hex(), d["rssi"], d["snr"], d["loss_pct"], d["proposed"], d["heard"], d["payload"].hex() or "-"))
                else:
                    L.append("VDEC %d.%d %s = 1 %d %d %d %d - - 0 0 0 0 0 %s" % (i, k, bytes(b).hex(), int(d["start"]), int(d["last"]), d["mode"], d["seq"], d["payload"].hex() or "-"))
            else:
                L.append("VDEC %d.%d %s = 0" % (i, k, bytes(b).hex()))
    for i in range(60):
        kind = r.randrange(1, 6)
        frm, to = r.choice(calls), r.choice(calls + ["CQ"])
        pos = rnd_pos()
        rssi, snr, mode = r.randrange(-128, 0), r.randrange(-20, 15), r.randrange(0, 3)
        raw = fmesh.enc_voce_sess(kind, frm, to, pos, rssi, snr, mode)
        L.append("SENC %d %d %s %s %s %d %d %d = %s" % (i, kind, frm, to, fmesh.pack_pos(pos).hex(), rssi, snr, mode, raw.hex()))
        for k in range(3):
            b = bytearray(raw)
            if k == 1:
                b = b[:r.randrange(2, len(b))]
            elif k == 2:
                b[r.randrange(0, len(b))] ^= 1 << r.randrange(8)
            d = fmesh.decode(bytes(b))
            if d and d.get("nome") == "VOCE_SESS":
                L.append("SDEC %d.%d %s = 1 %d %s %s %s %d %d %d" % (i, k, bytes(b).hex(), d["kind"], d["frm"], d["to"], fmesh.pack_pos(d["pos"]).hex(), d["rssi"], d["snr"], d["mode"]))
            else:
                L.append("SDEC %d.%d %s = 0" % (i, k, bytes(b).hex()))
    # annuncio CQ con l'ora (11/12/2026): codifica e decodifica, con i frame rovinati (troncati, ms oltre 999, incertezza 0)
    for i in range(40):
        frm = r.choice(calls); pos = rnd_pos()
        utc = r.randrange(1_700_000_000_000, 1_900_000_000_000); sigma = r.randrange(1, 1001); hops = r.randrange(0, 5)
        raw = fmesh.enc_voce_cq(frm, pos, utc, sigma, hops)
        L.append("CQT %d %s %s %d %d %d = %s" % (i, frm, fmesh.pack_pos(pos).hex(), utc, sigma, hops, raw.hex()))
        for k in range(4):
            b = bytearray(raw)
            if k == 1:
                b = b[:r.randrange(2, len(b))]
            elif k == 2:
                b[29] = 0x03; b[30] = 0xE8                      # millisecondi 1000
            elif k == 3:
                b[31] = 0; b[32] = 0                            # incertezza 0
            d = fmesh.decode(bytes(b))
            if d and d.get("nome") == "VOCE_SESS" and d["kind"] == 5:
                L.append("CQTD %d.%d %s = 1 %s %s %d %d %d" % (i, k, bytes(b).hex(), d["frm"], fmesh.pack_pos(d["pos"]).hex(), d["utc_ms"] if d["utc_ms"] is not None else -1, d["sigma_ms"], d["hops"]))
            else:
                L.append("CQTD %d.%d %s = 0" % (i, k, bytes(b).hex()))
    for i in range(40):
        fr = [bytes([r.randrange(256) for _ in range(3)] + [r.randrange(256) & 0xF0]) for _ in range(12)]
        packed = vd.pack_700c(fr)
        L.append("P700 %d %s = %s" % (i, b"".join(fr).hex(), packed.hex()))
    for lv in range(-1400, -799, 5):
        level = lv / 10.0
        m = vd.best_mode(level, "ALTE")
        L.append("BEST %r = %d" % (level, -1 if m is None else m))
    for a in range(-1300, -900, 37):
        for b in range(-1300, -900, 41):
            m = vd.group_mode([a / 10.0, b / 10.0], "ALTE")
            L.append("GROUP %r %r = %d" % (a / 10.0, b / 10.0, -1 if m is None else m))
    with open(os.path.join(out, "vocediretta.txt"), "w") as f:
        f.write("\n".join(L) + "\n")


def genera_voce_standard(out):
    """vocestandard.txt: voce standard V3 (tools/voce_standard.py): pacchetti, copia del ripetitore, ricevitore di turni, ritardo per qualita', conflitti di frequenza, memoria del vincitore,
    identificazione. Porta in C++ in firmware/v3/src/voice_std.h."""
    import frame_mesh as fmesh
    import voce_standard as vs
    r = random.Random(20261208)
    L = []
    calls = ["IU5HJU", "IK5PWR", "A", "I0ABC/P", "IZ5-FSN"]
    def rnd_pos():
        return {"loc": r.choice(["JN53ml", "JN54aa"])} if r.random() < 0.5 else {"lat": r.uniform(-80, 80), "lon": r.uniform(-170, 170)}
    for i in range(60):
        seq = r.randrange(256); call = r.choice(calls); pos = rnd_pos(); last = r.random() < 0.3; relayed = r.random() < 0.4
        audio = bytes(r.randrange(256) for _ in range(192 if not last or r.random() < 0.5 else r.randrange(0, 192)))
        rssi, snr, loss, heard = r.randrange(-128, 0), r.randrange(-20, 15), r.randrange(0, 101), r.randrange(256)
        try:
            raw = vs.enc(seq, audio, call, pos, last=last, relayed=relayed, rssi=rssi, snr=snr, loss_pct=loss, heard=heard)
        except ValueError:
            continue
        L.append("SENC %d %d %s %s %d %d %d %d %d %d %s = %s" % (i, seq, call, fmesh.pack_pos(pos).hex(), int(last), int(relayed), rssi, snr, loss, heard, audio.hex() or "-", raw.hex()))
        rc = vs.relay_copy(raw)
        L.append("SREL %d %s = %s" % (i, raw.hex(), rc.hex() if rc else "-"))
        for k in range(4):
            b = bytearray(raw)
            if k == 1 and len(b) > 3:
                b = b[:r.randrange(2, len(b))]
            elif k == 2:
                b[r.randrange(0, len(b))] ^= 1 << r.randrange(8)
            elif k == 3:
                b[2] ^= 0x1C      # un altro modo
            d = vs.dec(bytes(b))
            if d:
                if d["start"]:
                    L.append("SDEC %d.%d %s = 1 %d %d %d %d %s %s %d %d %d %d %s" % (i, k, bytes(b).hex(), int(d["relayed"]), int(d["start"]), int(d["last"]), d["seq"], d["call"], fmesh.pack_pos(d["pos"]).hex(), d["rssi"], d["snr"], d["loss_pct"], d["heard"], d["payload"].hex() or "-"))
                else:
                    L.append("SDEC %d.%d %s = 1 %d %d %d %d - - 0 0 0 0 %s" % (i, k, bytes(b).hex(), int(d["relayed"]), int(d["start"]), int(d["last"]), d["seq"], d["payload"].hex() or "-"))
            else:
                L.append("SDEC %d.%d %s = 0" % (i, k, bytes(b).hex()))
    def evs(ev):
        o = []
        for e in ev:
            if e[0] == "turno": o.append("T:%s" % (e[1] or "-"))
            elif e[0] == "audio": o.append("A:%d:%d" % (e[1], e[2]))
            elif e[0] == "doppio": o.append("D:%d" % e[1])
            else: o.append("F:%s:%d" % (e[1] or "-", e[2]))
        return ",".join(o) or "-"
    for i in range(80):
        rx = vs.TurnRx(); t = 0.0; ins = []; evl = []
        for turn in range(r.randrange(1, 4)):
            call = r.choice(calls); pos = {"loc": "JN53ml"}
            n = r.randrange(1, 25); first = r.randrange(0, 3) * r.randrange(0, 12) if r.random() < 0.3 else 0
            for s in range(first, n + first):
                last = s == n + first - 1 and r.random() < 0.7
                b = vs.enc(s, bytes(192) if not last else bytes(r.randrange(0, 192)), call, pos, last=last)
                if r.random() > 0.15:
                    ins.append((t, b))
                if r.random() < 0.5 and r.random() > 0.15:
                    ins.append((t + r.choice([0.1, 0.2, 0.28, 0.5]), vs.relay_copy(b)))
                t += 0.48
            t += r.choice([0.2, 1.0, 2.0, 5.0])
        ins.sort(key=lambda x: x[0])
        if r.random() < 0.2 and ins:
            ins.append((ins[-1][0] + 0.05, b"\x13\x0d"))
        for tt, b in ins:
            evl += rx.feed(b, tt)
        L.append("RX %d %d %s = %s" % (i, len(ins), " ".join("%.17g %s" % (tt, b.hex()) for tt, b in ins), evs(evl)))
    for m in range(-50, 260, 7):
        L.append("DELAY %r = %.17g" % (m / 10.0, vs.ritardo_elezione(m / 10.0)))
    nodes = [("IU5AAA/N", 433_475_000), ("IU5BBB/N", 433_500_000), ("IU5CCC/N", 433_900_000), ("IU5DDD/N", 433_700_000), ("IU5AAA/N", 433_600_000)]
    for i in range(60):
        sent = [(c, f + r.choice([0, 0, 100_000, -300_000, 249_999, 250_000]), 10000.0 - r.choice([0, 100, 1799, 1800, 1801, 4000])) for c, f in r.sample(nodes, r.randrange(0, 6))]
        mine = r.choice([433_475_000, 433_700_000, 434_200_000])
        res = vs.conflitti(mine, sent, 10000.0)
        L.append("CONF %d %d %d %s = %s" % (i, mine, len(sent), " ".join("%s %d %.17g" % x for x in sent) or "-", ",".join(res) or "-"))
    names = ["A", "B", "C", "N1"]
    for i in range(40):
        me = r.choice(names); mem = vs.Memoria(me); now = 0.0; steps = []; res = []
        for k in range(r.randrange(3, 14)):
            call = r.choice(["IK5XYZ", "IU5HJU"]); mio = r.randrange(-30, 250) / 10.0
            oth = {n: r.randrange(-30, 250) / 10.0 for n in r.sample([x for x in names if x != me], r.randrange(0, 3))}
            now += r.choice([1, 20, 60, 120, 301, 400]); inc = r.random() < 0.25
            res.append(int(mem.deve_ripetere(call, mio, oth, now, inc)))
            steps.append("%s %r %d %s %r %d" % (call, mio, len(oth), " ".join("%s %r" % kv for kv in oth.items()), now, int(inc)))
        L.append("MEM %d %s %d %s = %s" % (i, me, len(steps), " ; ".join(steps).replace("  ", " "), "".join(map(str, res))))
    for i in range(40):
        idn = vs.Identificazione(); now = 0.0; ops = []; res = []
        for k in range(r.randrange(3, 20)):
            op = r.choice(["T", "Q", "Q", "F"]); now += r.choice([1, 10, 29, 31, 100, 300, 601, 1000])
            if op == "T": idn.turno_finito(now); res.append("-")
            elif op == "F": idn.fatto(now); res.append("-")
            else: res.append("1" if idn.da_fare(now) else "0")
            ops.append("%s %r" % (op, now))
        L.append("ID %d %d %s = %s" % (i, len(ops), " ".join(ops), "".join(res)))
    with open(os.path.join(out, "vocestandard.txt"), "w") as f:
        f.write("\n".join(L) + "\n")


def genera_voce(out):
    """voce.txt: messaggio vocale come oggetto V3 (tools/voce_msg.py). Porta in C++ in firmware/v3/src/voice_msg.h."""
    import voce_msg as vm
    r = random.Random(20261207)
    L = []
    for i in range(40):
        n = r.choice([1, 2, 3, 50, 51, 500, vm.MAX_FRAMES])
        frames = [bytes((j * 13 + k + i) & 255 for k in range(8)) for j in range(n)]
        obj = vm.pack(frames)
        L.append("VCENC %d %d = %d %s %s %08x" % (i, n, len(obj), obj[:32].hex(), obj[-16:].hex(), zlib.crc32(obj) & 0xFFFFFFFF))
    for i in range(80):
        n = r.randint(1, 60)
        head = vm.pack([bytes(8)] * n)[:16]
        if r.random() < 0.3:
            b = bytearray(head); b[r.randrange(0, 16)] ^= 1 << r.randrange(8); head = bytes(b)
        np_ = vm.n_pieces(n)
        have = [r.random() < 0.8 for _ in range(np_ + r.choice([0, 0, 3]))]
        if r.random() < 0.1:
            have[0] = False
        h = vm.parse_header(head)
        L.append("VCPLAY %d %s %s = %s %d" % (i, head.hex(), "".join("1" if x else "0" for x in have), "-" if h is None else str(h[1]), vm.playable_frames(head, have)))
    with open(os.path.join(out, "voce.txt"), "w") as f:
        f.write("\n".join(L) + "\n")


def _mesh_summary(d):
    """Riassunto di un frame mesh decodificato (solo BEACON, GRUPPO, HAVE, GRAFO: gli altri tipi per il C++ non esistono e valgono '-')."""
    if d is None:
        return "-"
    n = d["nome"]
    if n == "BEACON":
        return "BEACON " + (d["call"] or "_")
    if n == "HAVE":
        return f"HAVE {d['obj']} {d['rev']} {d['base']} {d['bitmap']} {d['rssi']} {d['snr']} {d['loss_pct']}"
    if n == "GRAFO":
        return f"GRAFO {d['obj']} {d['rev']} {len(d['entries'])} " + " ".join(f"{p}:{a}:{b}" for p, a, b in d["entries"])
    if n == "GROUP":
        return f"GROUP {d['obj']} {d['code']} {d['rung']} {d['k']} {d['symbol_size']} {d['seed']} {d['start']} {d['mode']} {d['guard_ms'] // 10} {d['rev']} {len(d['members'])} " + " ".join(f"{c or '_'}:{st}:{t}" for c, st, t in d["members"])
    return "-"


def genera(out):
    os.makedirs(out, exist_ok=True)
    tutti = {}
    # 1. scenari guidati dal telefono (Phone + BleLink) registrati al confine del ponte
    sc = {
        "testo": dict(size=29, kind=bb.KIND_TEXT, seconds=30),
        "file20k": dict(size=20000, seconds=60),
        "file64k": dict(size=65536, seconds=90, mtu=247),
        "retx": dict(size=8000, retx=(1, 4), seconds=60),
        "interruzioni": dict(size=12000, mtu=100, drops=[(3.0, 9.0), (14.0, 16.0)], seconds=90),
        "sparito": dict(size=20000, drops=[(1.0, 500.0)], seconds=90),
        "annulla": dict(size=20000, cancel_at=6.0),
        "senza_posizione": dict(size=100, pos=False, seconds=5),
        "radio_fallita": dict(size=3000, radio_ok=False, seconds=30),
        "sx1262_r10": dict(size=2000, chip="SX1262", rung=10, seconds=200),
        "fsk_r1": dict(size=5000, rung=1, seconds=60),
    }
    for nome, kw in sc.items():
        righe = []
        scenario_telefono(nome, righe, **kw)
        tutti[nome] = righe
    # 2. errori e frame strani, ingressi diretti
    righe = []
    br = Traccia(righe, call=CALL, position={"loc": "JN53ab"})
    ok = bb.enc_begin(1, bb.KIND_FILE, b"x" * 100, "IK5XYZ", "a.bin")
    for cmd in (b"", bytes([bb.C_HELLO, 1]), bytes([bb.C_POSITION]), bytes([bb.C_POSITION]) + bytes([2]) + b"ABCDEF", bytes([bb.C_POSITION, 0]) + bytes([0xFF]) * 6,
                bytes([bb.C_POSITION]) + fm.pack_pos({"lat": 43.0, "lon": 11.0}), bytes([bb.C_POSITION]) + fm.pack_pos({"loc": "JN53ab"}) + b"x", b"\x99",
                bb.enc_begin(2, 9, b"x" * 10, "IK5XYZ"), bb.enc_begin(3, bb.KIND_TEXT, b"x" * 2000, "IK5XYZ"), bb.enc_begin(4, bb.KIND_FILE, b"x" * 70000, "IK5XYZ"),
                bb.enc_begin(5, bb.KIND_FILE, b"", "IK5XYZ"), ok[:-1], ok + b"\x00", bytes([bb.C_CANCEL, 0]), bytes([bb.C_CANCEL, 0, 1, 2]), bb.enc_obj_cmd(bb.C_CANCEL, 77),
                bb.enc_obj_cmd(bb.C_RESUME, 77), bb.enc_obj_cmd(bb.C_RX_ACK, 77), ok, bb.enc_begin(6, bb.KIND_FILE, b"y" * 50, "IZ5AAA"), bb.enc_obj_cmd(bb.C_CANCEL, 1),
                bb.enc_obj_cmd(bb.C_RESUME, 1), bb.enc_begin(8, bb.KIND_IMAGE, b"i" * 3000, "IK5XYZ", "foto.jpg", 160, 120, (1000, 2000, 3000))):
        br.on_command(cmd)
    for d in (b"", b"\x00\x01\x00\x00\x00", bb.enc_data(99, 0, b"x"), bb.enc_data(1, 0, b"x" * 10), bb.enc_data(8, 0, b"x" * 100)):
        br.on_data(d)
    for _ in range(300):
        br.tick(0.03)
    br.fine()
    tutti["ingressi"] = righe
    # 3. oggetto dalla radio verso il telefono
    righe = []
    br = Traccia(righe, call=CALL, position={"loc": "JN53ab"})
    br.radio_received(0xABCD, bb.KIND_IMAGE, payload(5000, 11), "IK5XYZ")
    br.on_command(bb.enc_obj_cmd(bb.C_RX_ACK, 0xABCD))
    br.on_disconnect()
    br.radio_received(1, bb.KIND_TEXT, b"ciao", "IK5XYZ")
    br.fine()
    tutti["rx"] = righe
    # 4. fuzz: 4000 frame casuali (la parte piu' severa: stesso esito su qualunque ingresso)
    righe = []
    br = Traccia(righe, call=CALL, position={"loc": "JN53ab"})
    r = random.Random(1234)
    validi = [bb.enc_begin(r.randrange(1, 60000), r.choice((0, 1, 2)), payload(r.choice((50, 1500, 5000)), 1), "IK5XYZ", "n"), bb.enc_obj_cmd(bb.C_RESUME, 1), bb.enc_obj_cmd(bb.C_CANCEL, 1)]
    for i in range(4000):
        n = r.randrange(0, 40)
        junk = bytes(r.getrandbits(8) for _ in range(n))
        if junk and r.random() < 0.5:
            junk = bytes([r.choice((1, 2, 0x10, 0x12, 0x13, 0x14, 0x99))]) + junk[1:]
        if r.random() < 0.05:
            junk = r.choice(validi)
            if r.random() < 0.5:
                junk = bytearray(junk)
                junk[r.randrange(len(junk))] ^= 1 << r.randrange(8)
                junk = bytes(junk)
        (br.on_command if r.random() < 0.7 else br.on_data)(junk)
        if r.random() < 0.3:
            br.tick(0.5)
    br.fine()
    tutti["fuzz"] = righe
    for nome, righe in tutti.items():
        with open(os.path.join(out, nome + ".txt"), "w") as f:
            f.write("\n".join(righe) + "\n")
    # 5. stime dei tempi (porta in C++ di estimate_seconds)
    with open(os.path.join(out, "estimate.txt"), "w") as f:
        for chip in ("SX1278", "SX1262"):
            for rid in range(len(pi.RUNGS)):
                for size in (1, 29, 255, 1024, 5000, 20000, 65536):
                    f.write(f"{chip} {rid} {size} {pi.estimate_seconds(size, rid, chip)!r} {pi.chunk_size(rid, chip)} {pi.frame_airtime_s(rid, 255)!r}\n")
    # 6. livello ricevuto stimato da RSSI (8 bit, fermo a -128) e SNR (1/12/2026): level_dbm
    with open(os.path.join(out, "livello.txt"), "w") as f:
        for rid in range(len(pi.RUNGS)):
            for rssi in (-128, -127, -126, -100, -60, 0):
                for snr in (-20, -12, -7, 0, 5, 12):
                    f.write(f"{rid} {rssi} {snr} {pi.level_dbm(rssi, snr, rid)!r}\n")
    genera_mesh(out)
    genera_rxgruppo(out)
    genera_gruppo_tx(out)
    genera_pingpong(out)
    genera_beacon(out)
    genera_testo(out)
    genera_msg(out)
    genera_voce(out)
    genera_voce_diretta(out)
    genera_voce_standard(out)
    genera_ota(out)
    return sorted(tutti) + ["estimate", "livello", "mesh", "rxgruppo", "gruppotx", "pingpong", "beacon", "testoframe", "msgframe", "voce", "vocediretta", "vocestandard", "ota"] + genera_frames(out)


def genera_ota(out):
    """ota.txt: la busta del firmware per l'OTA (tools/ota_image.py, firmware/v3/src/ota_image.h): buste valide, firmate e non, e rovinate in ogni modo, con la chiave e l'esito atteso."""
    import hashlib
    import ota_image as oi
    r = random.Random(20261211)
    key = bytes(range(16))
    L = []
    for i in range(30):
        n = r.choice([1, 2, 255, 256, 257, 511, 512, 513, 1000, 4096])
        payload = bytes([0xE9]) + bytes(r.randrange(256) for _ in range(n - 1))
        board, role = r.choice([1, 2, 3]), r.choice([1, 2])
        version, min_from = r.randrange(1, 60000), r.choice([0, 0, 50, 100])
        tag = "".join(r.choice("0123456789abcdef") for _ in range(r.choice([0, 7, 8])))
        signed = r.random() < 0.7
        img = oi.pack(payload, board, role, version, min_from, tag, key if signed else None)
        L.append("OTAIMG %d %d %d %d %d %s %d %s = %s" % (i, board, role, version, min_from, tag or "-", int(signed), hashlib.sha256(payload).hexdigest(), img.hex()))
        for k in range(6):                                                                  # le stesse buste rovinate: ogni esito lo calcola il riferimento Python
            b = bytearray(img)
            what = ("intatta", "bit nel programma", "bit nella firma", "bit nell'intestazione firmata", "magic", "troncata")[k]
            if k == 1:
                b[oi.HEADER + r.randrange(len(payload))] ^= 1 << r.randrange(8)
            elif k == 2:
                b[64 + r.randrange(32)] ^= 1 << r.randrange(8)
            elif k == 3:
                b[8 + r.randrange(4)] ^= 1 << r.randrange(8)
            elif k == 4:
                b[0] ^= 0x40
            elif k == 5:
                b = b[:len(b) - 1 - r.randrange(min(len(b) - 1, 50))]
            ok, msg = oi.verify(bytes(b), key)
            L.append("OTAV %d.%d %s %d = %s" % (i, k, bytes(b).hex(), int(ok), msg.replace(" ", "_")))
    with open(os.path.join(out, "ota.txt"), "w") as f:
        f.write("\n".join(L) + "\n")


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "firmware", "v3", "tests", "vettori")
    print("generati:", ", ".join(genera(out)))
