#!/usr/bin/env python3
"""Simulatore a tre (o piu') stazioni del protocollo immagini: un mittente, il ricevitore destinatario e uno o piu' ricevitori in piu' sullo stesso canale.
Estende tools/sim_immagini.py (due stazioni) senza cambiarlo: stesso protocollo (img_proto.py), stesso canale per ogni coppia; in piu':
  * ogni frame del mittente lo sente ciascun ricevitore con il proprio livello (offset in dB rispetto al destinatario);
  * le RISPOSTE dei ricevitori partono nello stesso istante (come il firmware: tutti rispondono dopo kGuardS) e si sovrappongono sul canale: se la piu' forte supera
    la seconda di `capture_db` (effetto cattura del LoRa) si sente solo quella, altrimenti si perdono tutte (una collisione);
  * un ricevitore che non e' il destinatario (invio indirizzato) tace, ma ascolta e puo' copiare l'oggetto in modo passivo.
STUDIO: modello semplice, mai confrontato con misure. Uso:  python3 tools/sim_immagini3.py   (tabella dei casi)   |   python3 -I tests/sim/test_sim_tre_stazioni.py"""
import argparse
import os
import random
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import protocollo_immagini as pi  # noqa: E402
import sim_immagini as sim  # noqa: E402
from img_proto import GUARD_S, MARGIN_UP_DB, PROBE_COUNT, Receiver, Sender  # noqa: E402
from sim_immagini import F_RETX, T, decode, noise_floor_dbm  # noqa: E402


class Rx:
    """Un ricevitore: stato del collegamento, protocollo, canale verso il mittente (livello proprio)."""
    def __init__(self, node, receiver, ch, offset_db):
        self.node, self.receiver, self.ch, self.offset_db = node, receiver, ch, offset_db


class Simulator3(sim.Simulator):
    def __init__(self, *args, extra=(), capture_db=6.0, group=None, accept=None, **kw):
        """extra: elenco di (nominativo, offset_dB, chip) dei ricevitori in piu' (offset rispetto al livello del destinatario). capture_db: soglia di cattura."""
        super().__init__(*args, **kw)
        if group:                      # CQ di gruppo: il mittente e' un GroupSender (n slot), il destinatario "principale" e' solo il primo ricevitore
            self.sender = Sender(self.sess, self.call_a, self.S.chip, self.S.tcxo, self.obj, self.layer_ends, self.budget, self.window, self.ricerca, PROBE_COUNT, "CQ", group)
        self.capture_db = capture_db
        self.collisions = 0
        self.reply_frames_lost_to_collision = 0
        seed = kw.get("seed", 1)
        self.rxs = [Rx(self.R, self.receiver, self.ch, 0.0)]
        for i, e in enumerate(extra):
            call, off, chip = e[:3]
            rkw = e[3] if len(e) > 3 else {}                      # opzioni del ricevitore (per esempio accept=False)
            ch = sim.Channel(self.ch.prx0 + off, self.ch.scenario, self.ch.extra, self.ch.when, self.ch.span, self.ch.fading, rng=random.Random(seed + 100 + i))
            self.rxs.append(Rx(sim.Node("R%d" % (i + 2), chip, False), Receiver(call, chip, False, self.window, self.incontro, **rkw), ch, off))

    # ----- mezzo -----
    def tick(self):
        self._events(self.S, self.S.tick(self.t, self.sender_scan_order, self.ricerca))
        for k, rx in enumerate(self.rxs):
            self._events(rx.node, rx.node.tick(self.t, rx.receiver.scan_order, self.ricerca))

    def air_tx(self, frame):
        """Il mittente trasmette: ritorna [(k, frame decodificato, potenza)] per i ricevitori che lo sentono. Avanza il tempo una volta."""
        rid = self.S.rung
        a = pi.frame_airtime_s(rid, len(frame)) if len(frame) else 0.0
        self.res.rung_time[rid] = self.res.rung_time.get(rid, 0.0) + a
        d = decode(frame)
        name = d["nome"] if d else "?"
        self.res.frames[name] = self.res.frames.get(name, 0) + 1
        self.advance(a)
        self.S.on_tx(self.t)
        hits = []
        for k, rx in enumerate(self.rxs):
            if rx.node.rung != rid:
                continue
            heard, p = rx.ch.success(self.t, rid, len(frame))
            if heard and self.drop_hook is not None and d is not None and self.drop_hook(d):
                heard = False
            if heard:
                rx.node.on_heard(self.t, d["tipo"] if d is not None else None, bool(d and d.get("reply")))
                hits.append((k, d, p))
        self.tr(self.S.name, f"{name} {len(frame)}B a R{rid} ({a * 1000:.0f} ms) -> sentito da {[h[0] for h in hits] or 'nessuno'}")
        return hits

    def react(self, k, d, p):
        rx = self.rxs[k]
        rid = self.S.rung
        rep = rx.receiver.on_frame(d, p, p - noise_floor_dbm(rid), self.t, rx.node.rung, rx.node.lost_since is not None)
        if rep.hold_until is not None:
            rx.node.hold_until = rep.hold_until
        return rep.frame, rep.rung_after

    def reply_phase(self, replies):
        """Le risposte (k, frame) partono insieme. Ritorna il frame decodificato che il mittente sente, o None. Conta le collisioni."""
        if not replies:
            return None
        rid = self.S.rung
        at = max(pi.frame_airtime_s(self.rxs[k].node.rung, len(fr)) for k, fr, _ in replies)
        for k, fr, _ in replies:
            self.res.rung_time[self.rxs[k].node.rung] = self.res.rung_time.get(self.rxs[k].node.rung, 0.0) + pi.frame_airtime_s(self.rxs[k].node.rung, len(fr))
            d0 = decode(fr)
            self.res.frames[d0["nome"] if d0 else "?"] = self.res.frames.get(d0["nome"] if d0 else "?", 0) + 1
        self.advance(at)
        for k, fr, _ in replies:
            self.rxs[k].node.on_tx(self.t)
        same = [(k, fr) for k, fr, _ in replies if self.rxs[k].node.rung == rid]
        if not same:
            return None
        if len(same) == 1:
            k, fr = same[0]
            heard, p = self.rxs[k].ch.success(self.t, rid, len(fr))
            d = decode(fr)
            if heard:
                self.S.on_heard(self.t, d["tipo"] if d else None, bool(d and d.get("reply")))
                self._last_rssi, self._last_snr = p, p - noise_floor_dbm(rid)
                return d
            return None
        # sovrapposizione
        self.collisions += 1
        pw = sorted(((self.rxs[k].ch.prx(self.t), k, fr) for k, fr in same), reverse=True)
        if pw[0][0] - pw[1][0] >= self.capture_db:
            p, k, fr = pw[0]
            heard, _ = self.rxs[k].ch.success(self.t, rid, len(fr))
            if heard:
                d = decode(fr)
                self.S.on_heard(self.t, d["tipo"] if d else None, bool(d and d.get("reply")))
                self._last_rssi, self._last_snr = p, p - noise_floor_dbm(rid)
                return d
            return None
        self.reply_frames_lost_to_collision += len(same)
        self.tr("--", f"collisione di {len(same)} risposte: perse")
        return None

    # ----- le azioni del mittente -----
    def exchange(self, frame, expect, tries=1):
        for _ in range(tries):
            replies = []
            for k, d, p in self.air_tx(frame):
                fr, _ = self.react(k, d, p)
                if fr is not None:
                    replies.append((k, fr, None))
            if replies:
                self.guard()
                rf = self.reply_phase(replies)
                if rf is not None and rf["tipo"] == expect:
                    self.guard()
                    return rf
            else:
                self.advance(pi.frame_airtime_s(self.S.rung, 20) + 2 * GUARD_S)
            self.guard()
        return None

    def do_probe(self, frames):
        for fr in frames:
            for k, d, p in self.air_tx(fr):
                self.react(k, d, p)
        replies = []
        for k, rx in enumerate(self.rxs):
            rep = rx.receiver.probe_report()
            if rep is not None:
                replies.append((k, rep, None))
        if not replies:
            self.advance(2 * GUARD_S)
            return None
        self.guard()
        rf = self.reply_phase(replies)
        self.guard()
        return rf

    def do_modeset(self, frame, target):
        hits = self.air_tx(frame)
        if not hits:
            return None
        replies, afters = [], []
        for k, d, p in hits:
            ack, after = self.react(k, d, p)
            if ack is not None:
                replies.append((k, ack, None))
                afters.append((k, after))
        if not replies:
            return None
        self.guard()
        rack = self.reply_phase(replies)
        for k, after in afters:                    # chi ha risposto passa al nuovo gradino alla fine del MODE-ACK, sia che il mittente senta o no
            if after is not None:
                self.set_rung(self.rxs[k].node, after)
        return rack

    def do_burst(self, frames):
        for fr in frames:
            hits = self.air_tx(fr)
            d = decode(fr)
            if d is not None and d["tipo"] == T["DATA"]:
                self.res.data_frames += 1
                if d["flags"] & F_RETX:
                    self.res.retx_frames += 1
            for k, dd, p in hits:
                self.react(k, dd, p)

    def do_status(self):
        self.guard()
        replies = [(k, rx.receiver.status(), None) for k, rx in enumerate(self.rxs) if rx.receiver.window_heard > 0]
        if not replies:
            return None
        rf = self.reply_phase(replies)
        self.guard()
        return rf

    # ----- CQ di gruppo: risposte a slot -----
    SLOT_BYTES = {T["HELLO"]: 30, T["ACCEPT"]: 8, T["MODE_ACK"]: 8, T["PROBE_REPORT"]: 12, T["STATUS"]: 24}

    def slot_phase(self, replies, nslots, kind):
        """replies: [(k, frame)] dei ricevitori; ognuno risponde nel proprio slot (reply_slot). Lo slot dura il tempo del frame piu' lungo previsto + guardia, per tutti gli `nslots`.
        Due risposte nello stesso slot si sovrappongono (cattura). Ritorna [(slot, frame decodificato)] di cio' che il mittente sente."""
        rid = self.S.rung
        slot_len = pi.frame_airtime_s(rid, self.SLOT_BYTES[kind]) + GUARD_S
        by = {}
        for k, fr in replies:
            sl = self.rxs[k].receiver.reply_slot()
            by.setdefault(0 if sl is None else sl, []).append((k, fr))
        t_start = self.t
        out = []
        for sl in sorted(by):
            if sl >= nslots:
                continue
            group = by[sl]
            for k, fr in group:
                d0 = decode(fr)
                self.res.frames[d0["nome"] if d0 else "?"] = self.res.frames.get(d0["nome"] if d0 else "?", 0) + 1
                self.res.rung_time[self.rxs[k].node.rung] = self.res.rung_time.get(self.rxs[k].node.rung, 0.0) + pi.frame_airtime_s(self.rxs[k].node.rung, len(fr))
            group = [(k, fr) for k, fr in group if self.rxs[k].node.rung == rid]
            if not group:
                continue
            t_at = t_start + sl * slot_len
            if len(group) == 1:
                k, fr = group[0]
                heard, p = self.rxs[k].ch.success(t_at, rid, len(fr))
                win = (k, fr, p) if heard else None
            else:
                self.collisions += 1
                pw = sorted(((self.rxs[k].ch.prx(t_at), k, fr) for k, fr in group), reverse=True)
                win = None
                if pw[0][0] - pw[1][0] >= self.capture_db:
                    heard, _ = self.rxs[pw[0][1]].ch.success(t_at, rid, len(pw[0][2]))
                    win = (pw[0][1], pw[0][2], pw[0][0]) if heard else None
            if win is not None:
                k, fr, p = win
                d = decode(fr)
                self.S.on_heard(t_at, d["tipo"] if d else None, bool(d and d.get("reply")))
                self._last_rssi, self._last_snr = p, p - noise_floor_dbm(rid)
                out.append((sl, d))
        for k, fr in replies:
            self.rxs[k].node.on_tx(t_start + nslots * slot_len)
        self.advance(nslots * slot_len)
        return out

    def gexchange(self, frame, expect, tries, nslots):
        for _ in range(tries):
            replies = []
            for k, d, p in self.air_tx(frame):
                fr, _ = self.react(k, d, p)
                if fr is not None:
                    replies.append((k, fr))
            self.guard()
            res = [(sl, d) for sl, d in self.slot_phase(replies, nslots, expect) if d["tipo"] == expect] if replies else []
            if res:
                self.guard()
                return res
            if not replies:
                self.advance(pi.frame_airtime_s(self.S.rung, 20) + 2 * GUARD_S)
            self.guard()
        return []

    def gprobe(self, frames, nslots):
        for fr in frames:
            for k, d, p in self.air_tx(fr):
                self.react(k, d, p)
        replies = [(k, rx.receiver.probe_report()) for k, rx in enumerate(self.rxs)]
        replies = [(k, fr) for k, fr in replies if fr is not None]
        if not replies:
            self.advance(2 * GUARD_S)
            return []
        self.guard()
        res = self.slot_phase(replies, nslots, T["PROBE_REPORT"])
        self.guard()
        return res

    def gmodeset(self, frame, target, nslots):
        replies, afters = [], []
        for k, d, p in self.air_tx(frame):
            ack, after = self.react(k, d, p)
            if ack is not None:
                replies.append((k, ack))
                afters.append((k, after))
        if not replies:
            return []
        self.guard()
        res = self.slot_phase(replies, nslots, T["MODE_ACK"])
        for k, after in afters:
            if after is not None:
                self.set_rung(self.rxs[k].node, after)
        return res

    def gstatus(self, nslots):
        self.guard()
        replies = [(k, rx.receiver.status()) for k, rx in enumerate(self.rxs) if rx.receiver.window_heard > 0]
        if not replies:
            return []
        res = self.slot_phase(replies, nslots, T["STATUS"])
        self.guard()
        return res

    def perform(self, a):
        k = a[0]
        if k == "gexchange":
            return self.gexchange(a[1], a[2], a[3], a[4])
        if k == "gprobe":
            return self.gprobe(a[1], a[2])
        if k == "gmodeset":
            return self.gmodeset(a[1], a[2], a[3])
        if k == "gstatus":
            return self.gstatus(a[1])
        return super().perform(a)

    def delivered(self):
        """Per ogni ricevitore: ha l'oggetto completo con CRC giusto (il mittente non lo sa)?"""
        return [bool(rx.receiver.done and rx.receiver.done[0]) for rx in self.rxs]


# ------------------------------------------------------------------------------------------------------------------------------ casi
CASI = [
    # nome, dest, extra (nominativo, offset dB), prx
    ("oggi, 2 ricevitori alla pari", None, [("IZ5FSN", 0.0, "SX1278")]),
    ("oggi, 2° ricevitore 6 dB più forte", None, [("IZ5FSN", 6.0, "SX1278")]),
    ("oggi, 2° ricevitore 10 dB più forte", None, [("IZ5FSN", 10.0, "SX1278")]),
    ("oggi, 2° ricevitore 6 dB più debole", None, [("IZ5FSN", -6.0, "SX1278")]),
    ("con destinatario, 2° alla pari", "IK5XYZ", [("IZ5FSN", 0.0, "SX1278")]),
    ("con destinatario, 2° 10 dB più forte", "IK5XYZ", [("IZ5FSN", 10.0, "SX1278")]),
    ("con destinatario, 2° 6 dB più debole", "IK5XYZ", [("IZ5FSN", -6.0, "SX1278")]),
]


def run_case(dest, extra, prx, seeds, size=5000, capture_db=6.0, budget=900.0):
    out = []
    for sd in range(seeds):
        ch = sim.Channel(prx, "costante", rng=random.Random(sd + 1))
        s = Simulator3(size, (1 / 3, 2 / 3, 1.0), ch, "SX1278", "SX1278", budget, sd + 1, dest=dest, extra=extra, capture_db=capture_db)
        r = s.run()
        d = s.delivered()
        out.append(dict(ok=r.ok and r.layers_delivered == 3, believed=r.ok, t=r.time_s, dest=d[0], other=d[1:], coll=s.collisions, fb=r.fallbacks, changes=len(r.rung_changes)))
    return out


def summarize(rows):
    n = len(rows)
    return dict(n=n, ok=sum(r["ok"] for r in rows), believed=sum(r["believed"] for r in rows), dest=sum(r["dest"] for r in rows), other=sum(all(r["other"]) for r in rows),
                t=statistics.median(r["t"] for r in rows), coll=statistics.mean(r["coll"] for r in rows), fb=statistics.mean(r["fb"] for r in rows))


def run_group(n, prx, seeds, size=5000, capture_db=6.0, budget=900.0, spread=0.0):
    """CQ di gruppo con n ricevitori (il primo e' IK5XYZ); `spread` dB: i livelli si distribuiscono da 0 a -spread."""
    out = []
    calls = ["IZ5FSN", "IW5ABC", "IK5DEF", "IU5GHI", "IZ5JKL", "IW5MNO", "IK5PQR"]
    saved = (Sender.GROUP_INSIDE_DB, Sender.GROUP_WEIGHT)
    Sender.GROUP_INSIDE_DB, Sender.GROUP_WEIGHT = -1e9, "peggiore"      # misura del meccanismo a slot (prima versione: decide la piu' debole): nessuno resta fuori dalla media (la media ponderata si prova con run_group_retry)
    for sd in range(seeds):
        ch = sim.Channel(prx, "costante", rng=random.Random(sd + 1))
        extra = [(calls[i], -spread * (i + 1) / max(1, n - 1), "SX1278") for i in range(n - 1)]
        s = Simulator3(size, (1 / 3, 2 / 3, 1.0), ch, "SX1278", "SX1278", budget, sd + 1, extra=extra, capture_db=capture_db, group=8)
        r = s.run()
        d = s.delivered()
        out.append(dict(ok=r.ok and r.layers_delivered == 3, t=r.time_s, n_ok=sum(d), n=n, coll=s.collisions, members=len([m for m in s.sender.members if m["alive"]]), t_hello=r.t_hello))
    Sender.GROUP_INSIDE_DB, Sender.GROUP_WEIGHT = saved
    return out


def main_gruppo(a):
    print(f"CQ di gruppo (risposte a turni, 8 slot): oggetto {a.size} B, cattura {a.capture:g} dB, {a.seeds} prove per caso; confronto con N invii punto-punto uno dopo l'altro")
    for prx in a.prx:
        for spread in (0.0, 10.0):
            print(f"\nlivello del primo ricevitore {prx:g} dBm, livelli distribuiti su {spread:g} dB")
            print(f"{'ricevitori':>10} {'tutti serviti':>14} {'serviti (media)':>16} {'tempo gruppo':>13} {'di cui incontro':>16} {'N invii P2P':>12}")
            for n in (1, 2, 3, 4, 6, 8):
                rows = run_group(n, prx, a.seeds, a.size, a.capture, spread=spread)
                one = []
                for sd in range(a.seeds):
                    ch = sim.Channel(prx, "costante", rng=random.Random(sd + 1))
                    ss = sim.Simulator(a.size, (1 / 3, 2 / 3, 1.0), ch, "SX1278", "SX1278", 900.0, sd + 1, dest="IK5XYZ")
                    one.append(ss.run().time_s)
                print(f"{n:>10} {sum(r['n_ok'] == n for r in rows):>10}/{a.seeds:<3} {statistics.mean(r['n_ok'] for r in rows):>16.1f} {pi.fmt_time(statistics.median(r['t'] for r in rows)):>13} "
                      f"{pi.fmt_time(statistics.median(r['t_hello'] for r in rows)):>16} {pi.fmt_time(n * statistics.median(one)):>12}")


def run_group_retry(levels, seed, size=5000, capture_db=6.0, budget=900.0, confirm=True):
    """Gruppo di 4 con media ponderata e poi ritentativo (migliore, poi peggiore fra quelle rimaste senza oggetto). levels: livello di ogni stazione in dBm.
    Ritorna un dizionario: chi ha l'oggetto dopo il gruppo e dopo il ritentativo, tempi, ordine dei ritentativi."""
    calls = ["IK5XYZ", "IZ5FSN", "IW5ABC", "IK5DEF"][:len(levels)]
    ch = sim.Channel(levels[0], "costante", rng=random.Random(seed))
    extra = [(calls[i], levels[i] - levels[0], "SX1278") for i in range(1, len(levels))]
    s = Simulator3(size, (1 / 3, 2 / 3, 1.0), ch, "SX1278", "SX1278", budget, seed, extra=extra, capture_db=capture_db, group=4)
    r = s.run()
    have = s.delivered()
    out = dict(after_group=list(have), t_group=r.time_s, group_ok=r.ok, targets=[], t_retry=0.0, inside=[m["call"].upper() for m in s.sender.members if m["alive"]],
               outside=list(s.sender.outside), rung=r.rung_changes[-1][3] if r.rung_changes else None)
    if r.ok:
        targets = s.sender.retry_targets()
    else:
        targets = [(c, s.sender.cover.get(c)) for c in calls if c not in [m["call"].upper() for m in s.sender.members]][:2]
    targets = [t for t in targets if not have[calls.index(t[0])]] if all(t[0] in calls for t in targets) else targets
    out["targets"] = [t[0] for t in targets]
    final = list(have)
    if confirm:
        for call, _ in targets:
            i = calls.index(call)
            ch2 = sim.Channel(levels[i], "costante", rng=random.Random(seed + 50 + i))
            s2 = sim.Simulator(size, (1 / 3, 2 / 3, 1.0), ch2, "SX1278", "SX1278", budget, seed + 50 + i, call_b=call, dest=call)
            r2 = s2.run()
            out["t_retry"] += r2.time_s
            final[i] = final[i] or (r2.ok and r2.layers_delivered == 3)
    out["final"] = final
    return out


def main_media(a):
    print(f"Gruppo di 4 con media ponderata e ritentativo (migliore, poi peggiore): oggetto {a.size} B, cattura {a.capture:g} dB, {a.seeds} prove; livelli a caso fra {a.lo:g} e {a.hi:g} dBm")
    rng = random.Random(7)
    rows = []
    for sd in range(a.seeds):
        lv = sorted((rng.uniform(a.lo, a.hi) for _ in range(4)), reverse=True)
        res = run_group_retry(lv, sd + 1, a.size, a.capture)
        # confronto: 4 invii punto-punto di fila
        seq_t, seq_ok = 0.0, 0
        for i, l in enumerate(lv):
            c2 = sim.Channel(l, "costante", rng=random.Random(sd + 200 + i))
            r2 = sim.Simulator(a.size, (1 / 3, 2 / 3, 1.0), c2, "SX1278", "SX1278", 900.0, sd + 200 + i, dest="IK5XYZ").run()
            seq_t += r2.time_s
            seq_ok += r2.ok and r2.layers_delivered == 3
        rows.append((res, seq_t, seq_ok))
    n = len(rows)
    print(f"{'':36} {'servite (media su 4)':>22} {'tutte e 4':>10} {'tempo mediano':>14}")
    g = [sum(r["after_group"]) for r, _, _ in rows]
    f_ = [sum(r["final"]) for r, _, _ in rows]
    print(f"{'solo gruppo':36} {statistics.mean(g):>22.2f} {sum(x == 4 for x in g):>7}/{n:<2} {pi.fmt_time(statistics.median(r['t_group'] for r, _, _ in rows)):>14}")
    print(f"{'gruppo + ritentativo (migliore, peggiore)':36} {statistics.mean(f_):>22.2f} {sum(x == 4 for x in f_):>7}/{n:<2} {pi.fmt_time(statistics.median(r['t_group'] + r['t_retry'] for r, _, _ in rows)):>14}")
    print(f"{'4 invii punto-punto di fila':36} {statistics.mean(x[2] for x in rows):>22.2f} {sum(x[2] == 4 for x in rows):>7}/{n:<2} {pi.fmt_time(statistics.median(x[1] for x in rows)):>14}")
    print(f"escluse dalla media in media: {statistics.mean(len(r['outside']) for r, _, _ in rows):.2f} stazioni; ritentativi proposti in media: {statistics.mean(len(r['targets']) for r, _, _ in rows):.2f}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seeds", type=int, default=20)
    ap.add_argument("--prx", type=float, nargs="+", default=[-100.0, -125.0])
    ap.add_argument("--capture", type=float, default=6.0)
    ap.add_argument("--size", type=int, default=5000)
    ap.add_argument("--gruppo", action="store_true", help="tabella del CQ di gruppo (risposte a turni)")
    ap.add_argument("--media", action="store_true", help="gruppo di 4 con media ponderata e ritentativo")
    ap.add_argument("--lo", type=float, default=-132.0)
    ap.add_argument("--hi", type=float, default=-95.0)
    a = ap.parse_args()
    if a.media:
        main_media(a)
        return
    if a.gruppo:
        main_gruppo(a)
        return
    for prx in a.prx:
        print(f"\nlivello del destinatario {prx:g} dBm, oggetto {a.size} B, cattura {a.capture:g} dB, {a.seeds} prove per caso")
        print(f"{'caso':44} {'al destinat.':>12} {'mittente crede ok':>18} {'al 2° ricev.':>13} {'tempo mediano':>14} {'collisioni':>11} {'ricerche':>9}")
        for name, dest, extra in CASI:
            s = summarize(run_case(dest, extra, prx, a.seeds, a.size, a.capture))
            print(f"{name:44} {s['dest']:>9}/{s['n']:<2} {s['believed']:>15}/{s['n']:<2} {s['other']:>10}/{s['n']:<2} {pi.fmt_time(s['t']):>14} {s['coll']:>11.1f} {s['fb']:>9.1f}")


if __name__ == "__main__":
    main()
