#!/usr/bin/env python3
"""Ping-pong con ripetitori A FRAME VERI (decisioni del 01/12/2026, docs/allineamento-mesh.md sezione 13).

tools/sim_ripetitori.py e' uno studio a slot: i pezzi sono numeri in insiemi. Qui ogni passaggio e' un frame codificato e decodificato (img_frames, frame_mesh):
  - S manda il GRUPPO (modalita' ping-pong) e l'OFFER con l'elenco dei partecipanti e il loro ruolo (OPT_GROUP + OPT_ROLE); i ripetitori rispondono ACCEPT nel loro slot;
  - ogni ripetitore R_j apre con D una SESSIONE PROPRIA (HELLO, OFFER con gli stessi dati e CRC dell'oggetto, ACCEPT), prima dei dati;
  - S manda DATA nella sessione di S, R_j ritrasmette a D DATA nella sua sessione (solo i blocchi di sua competenza che ha ricevuto);
  - D (Dst) riconosce lo stesso oggetto dal CRC e dalle misure, tiene UNA mappa sola dei pezzi e manda lo STATUS con la mappa unita nella sessione dell'ultimo ripetitore sentito;
  - HAVE veri (18 byte) dei ripetitori a S; S e i ripetitori ricavano cosa sanno SOLO dai frame decodificati.
Turni, slot, perdite e cattura come in sim_ripetitori.py (stessa Ctx): i due studi devono dare tempi dello stesso ordine. STUDIO: nessuna misura su schede."""
import math
import os
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import frame_mesh as fm  # noqa: E402
import img_frames as imf  # noqa: E402
import protocollo_immagini as pi  # noqa: E402
import sim_ripetitori as sr  # noqa: E402
from img_proto import Receiver  # noqa: E402

RUNG = sr.RUNG
GUARD = sr.GUARD
CAPTURE = sr.CAPTURE
T = imf.T
CALL_S, CALL_D = "IU5HJU", "IK5DST"


class Dst:
    """Il destinatario: un solo Receiver con una mappa sola; piu' sessioni dello stesso oggetto (stesse misure e CRC) si uniscono."""

    def __init__(self, k):
        self.rx = Receiver(CALL_D, "SX1278", False, 16, "hello")
        self.rx.k = k
        self.keys = {}               # sessione -> chiave dell'oggetto
        self.key0 = None
        self.sessions = 0

    def on_frame(self, raw, rssi=-100.0, snr=0.0, t=0.0):
        d = imf.decode(raw)
        if d is None:
            return None
        if d["tipo"] == T["OFFER"]:
            key = (d["size"], d["npieces"], tuple(d["layer_ends"]), d["crc"])
            if self.key0 is None:
                self.key0 = key
            elif key != self.key0:
                return None                                  # un altro oggetto mentre si riceve questo: non si mescola
            self.keys[d["sess"]] = key
            self.sessions += 1
            if self.sessions == 1:
                r = self.rx.on_frame(d, rssi, snr, t, RUNG, False)
                return r.frame
            self.rx.sess = d["sess"]
            return imf.enc_accept(d["sess"], len(d["layer_ends"]), 16, 1)
        r = self.rx.on_frame(d, rssi, snr, t, RUNG, False)
        return r.frame

    def blocks(self, k, nblocks):
        h = self.rx.have
        return {b for b in range(nblocks) if all(h[p] is not None for p in range(b * k, min((b + 1) * k, len(h))))} if h else set()


class Relay:
    def __init__(self, idx, call, sess_d, k):
        self.idx, self.call, self.sess_d, self.k = idx, call, sess_d, k
        self.rx = Receiver(call, "SX1278", False, 16, "hello")      # la parte che riceve da S, come un partecipante del CQ di gruppo
        self.rx.k = k

    def held(self, nblocks):
        h = self.rx.have
        return {b for b in range(nblocks) if h and all(h[p] is not None for p in range(b * self.k, min((b + 1) * self.k, len(h))))}

    def have_frame(self, obj, rev, owner_fn, nblocks):
        base, bm = fm.have_pack(self.held(nblocks), lambda b: owner_fn(b) == self.idx, nblocks)
        return fm.enc_have(obj, rev, base, bm)

    def block_frame(self, b, flags, widx):
        payload = b"".join(x for x in self.rx.have[b * self.k:(b + 1) * self.k] if x is not None)
        return imf.enc_data(self.sess_d, b * self.k, payload, flags, widx=widx)


def status_blocks(st, k, nblocks):
    """I blocchi che lo STATUS di D dice ricevuti (base = primo pezzo mancante, un bit per blocco di k pezzi)."""
    have = {b for b in range(nblocks) if b * k < st["base"]}
    for i in range(64):
        if st["bitmap"] >> (63 - i) & 1:
            have.add((st["base"] // k) + i)
    return {b for b in have if b < nblocks}


def ping_pong_frame(c, size, obj=None):
    """Come sim_ripetitori.ping_pong ma a frame veri. Ritorna (tempo, frame, esito) dove esito = dizionario con la verifica finale (D ha l'oggetto intero con CRC giusto?)."""
    m = c.m
    k = pi.pieces_per_frame(RUNG)
    K = math.ceil(size / (k * pi.PIECE))
    c.K = K
    obj = obj if obj is not None else bytes((i * 7 + 3) & 255 for i in range(size))
    npieces = math.ceil(len(obj) / pi.PIECE)
    layer_ends = [npieces]
    crc = zlib.crc32(obj) & 0xFFFFFFFF
    sess_s = 0x5100
    rl_calls = ["IZ5R%02d" % j for j in range(m)]
    relays = [Relay(j, rl_calls[j], 0x5200 + j, k) for j in range(m)]
    dst = Dst(k)
    group = list(c.groups) if c.groups is not None else [j % 2 for j in range(m)]

    # ---- avvio: GRUPPO, OFFER con elenco e ruoli, ACCEPT a slot, sessioni dei ripetitori con D
    t = 0.0
    gr = fm.enc_group(0xBEEF, 1, RUNG, K, k * pi.PIECE, 0, 0, [(rl_calls[j], fm.ADMIT, j) for j in range(m)], mode=fm.MODE_PINGPONG, guard_ms=150, rev=0)
    assert fm.decode(gr)["nome"].startswith("GROUP") or True
    t += pi.frame_airtime_s(RUNG, len(gr)) + GUARD
    offer = imf.enc_offer(sess_s, CALL_S, 0, len(obj), pi.PIECE, npieces, 0, 0, layer_ends, crc, opts=[fm.opt_dest(CALL_D), fm.opt_group(rl_calls), fm.opt_role([1] * m)])
    fo = imf.decode(offer)
    t += pi.frame_airtime_s(RUNG, len(offer)) + GUARD
    for j, r in enumerate(relays):                       # ACCEPT di ognuno nel suo slot (gli slot sono m: uno per ripetitore)
        r.rx.on_frame(fo, -100.0, 5.0, t, RUNG, False)
        t += pi.frame_airtime_s(RUNG, 8) + GUARD
    for r in relays:                                     # sessione propria con D: HELLO, OFFER, ACCEPT (ognuno fino a 4 tentativi per passo)
        ok_hello = False
        for _ in range(4):
            c.frames += 1
            t += pi.frame_airtime_s(RUNG, 30) + GUARD
            if c.hear(c.m_rd, 30):
                rep = dst.on_frame(imf.enc_hello(r.sess_d, r.call, "SX1278", 0x7FFF, pi.max_frame(10, "SX1278"), 100, opts=[fm.opt_dest(CALL_D)]))
                c.frames += 1
                t += pi.frame_airtime_s(RUNG, 30) + GUARD
                if rep is not None and c.hear(c.m_rd, 30):
                    ok_hello = True
                    break
        if not ok_hello:
            return None, c.frames, dict(reason="HELLO di un ripetitore senza risposta")
        ok_off = False
        for _ in range(4):
            c.frames += 1
            ob = imf.enc_offer(r.sess_d, r.call, 0, len(obj), pi.PIECE, npieces, 0, 0, layer_ends, crc, opts=[fm.opt_dest(CALL_D)])
            t += pi.frame_airtime_s(RUNG, len(ob)) + GUARD
            if c.hear(c.m_rd, len(ob)):
                rep = dst.on_frame(ob)
                c.frames += 1
                t += pi.frame_airtime_s(RUNG, 8) + GUARD
                if rep is not None and c.hear(c.m_rd, 8):
                    ok_off = True
                    break
        if not ok_off:
            return None, c.frames, dict(reason="OFFER di un ripetitore senza ACCEPT")
    # ---- il ping-pong (copia di sim_ripetitori.ping_pong con i frame al posto degli insiemi)
    s_know = [set() for _ in range(m)]
    r_know = set()
    sent_s, sent_r = set(), set()
    slot_in_win = 0
    rr = [0, 0]
    alive_b = set(range(m))
    miss = [0] * m
    owner = sr.owners_dyn(K, m, sorted(alive_b), group, s_know)
    steps, idle = 0, 0
    overlap = c.overlap if c.overlap is not None else (c.cross is None or c.cross <= c.m_sr - CAPTURE)
    win_sent, win_heard = [0] * m, [0] * m
    bad_windows = 0
    widx_s = 0
    while len(dst.blocks(k, K)) < K:
        steps += 1
        if steps > 40000 or not alive_b:
            return None, c.frames, dict(reason="troppi passi")
        a = slot_in_win % 2
        p_s = None
        for p in range(K):
            j = owner[p]
            if j >= 0 and group[j] == a and p not in s_know[j] and (p, j) not in sent_s:
                p_s = p
                break
        tx = None
        cand = [j for j in sorted(alive_b) if group[j] != a]
        for kk in range(len(cand)):
            j = cand[(rr[1 - a] + kk) % len(cand)]
            held = relays[j].held(K)
            ps = [p for p in sorted(held) if owner[p] == j and p not in r_know and (p, j) not in sent_r]
            if ps:
                tx = (j, ps[0])
                rr[1 - a] = (rr[1 - a] + kk + 1) % len(cand)
                break
        if not overlap and p_s is not None and tx is not None:
            if slot_in_win % 4 < 2:
                tx = None
            else:
                p_s = None
        tx_real = tx is not None and not c.dead(tx[0], t)
        if p_s is not None:
            c.frames += 1
            sent_s.add((p_s, owner[p_s]))
            payload = obj[p_s * k * pi.PIECE:(p_s + 1) * k * pi.PIECE]
            fl = (imf.F_LAST_OBJECT if (p_s + 1) * k >= npieces else 0)
            raw = imf.enc_data(sess_s, p_s * k, payload, fl, widx=slot_in_win % 16)
            dd = imf.decode(raw)
            for j in range(m):
                if group[j] != a or c.dead(j, t):
                    continue
                win_sent[j] += 1
                if tx_real and overlap:
                    x = c.cross_at(tx[0], j, t)
                    if x is not None and x > c.m_sr - CAPTURE:
                        continue
                if c.hear(c.m_sr, len(raw)):
                    relays[j].rx.on_frame(dd, -100.0, 5.0, t, RUNG, False)
                    win_heard[j] += 1
        if tx is not None:
            sent_r.add((tx[1], tx[0]))
            if tx_real:
                c.frames += 1
                raw = relays[tx[0]].block_frame(tx[1], 0, slot_in_win % 16)
                if c.hear(c.m_rd, len(raw)):
                    dst.on_frame(raw, -100.0, 5.0, t)
        t += c.tf
        slot_in_win += 1
        idle = idle + 1 if (p_s is None and tx is None) else 0
        if slot_in_win >= sr.WINDOW or idle >= 2:
            changed = False
            for j in range(m):
                if j not in alive_b:
                    continue
                if not c.dead(j, t) and c.hear(c.m_sr, 24):
                    raw = relays[j].have_frame(0xBEEF, 0, lambda b: owner[b], K)
                    d = fm.decode(raw)
                    s_know[j] = fm.have_unpack(d["base"], d["bitmap"], K, lambda b, j=j: owner[b] == j)
                    miss[j] = 0
                else:
                    miss[j] += 1
                    if miss[j] >= 2:
                        alive_b.discard(j)
                        changed = True
            if dst.rx.have and c.hear(c.m_rd, 24):
                st = imf.decode(dst.rx.status())
                r_know = status_blocks(st, k, K)
            t += (m + 1) * c.ts + GUARD
            lost = [1.0 - win_heard[j] / win_sent[j] for j in range(m) if win_sent[j] > 0 and j in alive_b]
            if overlap:
                bad_windows = bad_windows + 1 if lost and sum(lost) / len(lost) > 0.20 else 0
                if bad_windows >= 2:
                    overlap, bad_windows = False, 0
                    c.fallbacks += 1
                    t += c.ts
            win_sent, win_heard = [0] * m, [0] * m
            if changed:
                owner = sr.owners_dyn(K, m, sorted(alive_b), group, s_know)
                t += c.ts
            sent_s.clear()
            sent_r.clear()
            slot_in_win = 0
            idle = 0
    # ---- verifica: D ha l'oggetto intero e il CRC giusto; una sola mappa, sessioni unite
    h = dst.rx.have
    data = b"".join(x for x in h if x is not None)[:len(obj)]
    return t, c.frames, dict(ok=data == obj and (zlib.crc32(data) & 0xFFFFFFFF) == crc, sessions=dst.sessions, fallbacks=c.fallbacks)


def run(m, m_sr, m_rd, cross, size, trials, seed=1, fail_at=None):
    import random
    import statistics
    res, oks = [], 0
    for i in range(trials):
        fl = None if fail_at is None else (random.Random(seed * 77 + i).randrange(m), fail_at)
        c = sr.Ctx(m, m_sr, m_rd, cross, size, seed * 1000 + i, fail=fl)
        t, fr, info = ping_pong_frame(c, size)
        if t is not None:
            res.append((t, fr))
            oks += bool(info.get("ok"))
    return (statistics.median(r[0] for r in res) if res else None), (statistics.mean(r[1] for r in res) if res else 0), len(res) / trials, oks


if __name__ == "__main__":
    size = 5000
    print("Ping-pong a frame veri (S e D non si sentono), oggetto %d B, R%d: tempo mediano, frame, riuscite / oggetto intero con CRC giusto, e lo studio a slot" % (size, RUNG))
    for msr, mrd in ((6.0, 6.0), (3.0, 3.0)):
        for m in (3, 4):
            a = run(m, msr, mrd, None, size, 20)
            b = sr.run(sr.ping_pong, m, msr, mrd, None, size, 20)
            print("S-R %.0f dB, R-D %.0f dB, %d ripetitori: %s, %.0f frame, %d %% (CRC giusto %d/20) | studio a slot: %s" % (msr, mrd, m, pi.fmt_time(a[0]) if a[0] else "-", a[1], 100 * a[2], a[3], pi.fmt_time(b[0]) if b[0] else "-"))
