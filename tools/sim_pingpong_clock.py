#!/usr/bin/env python3
"""Ping-pong A OROLOGIO con stazioni indipendenti (decisioni del 02/12/2026): S, i ripetitori e D non vedono nulla dell'altro; ognuno decide cosa fare solo da
  - l'ora UTC che legge (con il proprio scarto di orologio) e l'inizio degli slot scritto nel GRUPPO (start_utc),
  - l'elenco del GRUPPO (gruppo pari/dispari di ogni ripetitore, proprietari dei blocchi),
  - i frame che sente (DATA, HAVE, STATUS).
Finestra = 16 slot DATA + una HAVE per ripetitore (nel suo slot) + lo STATUS di D. Turno dei ripetitori verso D: rotazione fissa dall'orologio (tools/pingpong.py: select_slot_clock);
il ripetitore dell'ultimo slot manda sempre un frame con il flag di ultima finestra (anche vuoto); D manda lo STATUS dopo quel frame, aspettando gli slot delle HAVE.
Una radio che trasmette non sente: uno scarto d'orologio oltre la guardia fa perdere i frame (e' questo che il simulatore misura). Senza cadute di ripetitori (versione 1). STUDIO: nessuna misura."""
import heapq
import math
import os
import random
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import frame_mesh as fm  # noqa: E402
import img_frames as imf  # noqa: E402
import pingpong as pp  # noqa: E402
import protocollo_immagini as pi  # noqa: E402
import sim_ripetitori as sr  # noqa: E402
import sim_ripetitori_frame as srf  # noqa: E402

RUNG, GUARD, WINDOW = sr.RUNG, sr.GUARD, sr.WINDOW
T = imf.T


class Station:
    def __init__(self, name, off):
        self.name, self.off = name, off          # scarto dell'orologio: l'ora che legge = ora vera + off
        self.tx = []                             # intervalli (inizio, fine) in cui trasmette


class Sim:
    def __init__(self, m, m_sr, m_rd, size, seed, offsets, guard=GUARD, groups=None, fail=None):
        self.c = sr.Ctx(m, m_sr, m_rd, None, size, seed)
        c = self.c
        self.m, self.size = m, size
        self.k = pi.pieces_per_frame(RUNG)
        self.K = math.ceil(size / (self.k * pi.PIECE))
        c.K = self.K
        self.obj = bytes((i * 7 + 3) & 255 for i in range(size))
        self.npieces = math.ceil(size / pi.PIECE)
        self.crc = zlib.crc32(self.obj) & 0xFFFFFFFF
        self.L = pi.frame_airtime_s(RUNG, pi.DATA_HEADER + self.k * pi.PIECE) + guard         # slot DATA
        self.H = pi.frame_airtime_s(RUNG, 24) + guard                                         # slot HAVE e STATUS
        self.Wl = self.H + WINDOW * self.L + (m + 1) * self.H + guard                          # finestra intera: slot di controllo (GRUPPO) + DATA + HAVE + STATUS
        self.fail = fail                                                                      # (ripetitore, secondo in cui cade): da li' non trasmette ne' sente
        self.group = list(groups) if groups else [j % 2 for j in range(m)]
        self.alive = list(range(m))
        self.owner = self.owners_for(self.alive)                                              # dal GRUPPO: uguale per tutti
        self.ralive = [list(self.alive) for _ in range(m)]                                    # la vista di ogni ripetitore (cambia solo con un GRUPPO di revisione nuova)
        self.rowner = [list(self.owner) for _ in range(m)]
        self.rrev = [0] * m
        self.rev, self.rev_left, self.miss = 0, 0, [0] * m
        self.S = Station("S", offsets[0])
        self.R = [Station("R%d" % j, offsets[1 + j]) for j in range(m)]
        self.Dst = Station("D", 0.0)
        self.rel = [srf.Relay(j, "IZ5R%02d" % j, 0x5200 + j, self.k) for j in range(m)]
        self.dst = srf.Dst(self.k)
        for r in self.rel:                                   # sessioni gia' aperte (la fase di apertura e' provata in sim_ripetitori_frame)
            fo = imf.decode(imf.enc_offer(0x5100, "IU5HJU", 0, size, pi.PIECE, self.npieces, 0, 0, [self.npieces], self.crc,
                                          opts=[fm.opt_dest(srf.CALL_D), fm.opt_group([x.call for x in self.rel]), fm.opt_role([1] * m)]))
            r.rx.on_frame(fo, -100.0, 5.0, 0.0, RUNG, False)
            self.dst.on_frame(imf.enc_offer(r.sess_d, r.call, 0, size, pi.PIECE, self.npieces, 0, 0, [self.npieces], self.crc, opts=[fm.opt_dest(srf.CALL_D)]))
        self.s_know = [set() for _ in range(m)]
        self.sent_s = set()
        self.r_know = [set() for _ in range(m)]              # cio' che ogni ripetitore sa che D ha (dagli STATUS che sente)
        self.sent_r = [set() for _ in range(m)]
        self.have_heard = [False] * m
        self.status_heard = [False] * m
        self.q, self.seq = [], 0
        self.t_done = None
        self.frames = 0
        self.collisions = 0

    def owners_for(self, alive):
        """Proprietari dei blocchi dall'elenco dei vivi: stessa regola per tutti (senza la conoscenza delle HAVE, che hanno solo S)."""
        return pp.owners_dyn(self.K, alive, self.group, [set() for _ in range(self.m)])

    def dead(self, j, t):
        return self.fail is not None and self.fail[0] == j and t >= self.fail[1]

    # ---- coda eventi
    def at(self, t, kind, *a):
        self.seq += 1
        heapq.heappush(self.q, (t, self.seq, kind, a))

    def local_to_true(self, st, local):
        return local - st.off

    # ---- aria
    def send(self, st, raw, t0, to):
        """st trasmette `raw` da t0; `to` = lista di (stazione, margine). Consegna a fine frame se la radio ricevente non stava trasmettendo."""
        dur = pi.frame_airtime_s(RUNG, len(raw))
        st.tx.append((t0, t0 + dur))
        self.frames += 1
        self.at(t0 + dur, "rx", st, raw, to, t0)

    def busy(self, st, a, b):
        return any(s < b and e > a for s, e in st.tx)

    # ---- finestra
    def start_window(self, w):
        T0 = w * self.Wl
        m = self.m
        D0 = T0 + self.H                                      # i DATA cominciano dopo lo slot di controllo
        self.at(self.local_to_true(self.S, T0), "s_ctl", w)
        for i in range(WINDOW):
            self.at(self.local_to_true(self.S, D0 + i * self.L), "s_data", i, w)
        for j in range(m):
            for i in range(WINDOW):
                self.at(self.local_to_true(self.R[j], D0 + i * self.L), "r_data", j, i, w)
            self.at(self.local_to_true(self.R[j], D0 + WINDOW * self.L + j * self.H), "r_have", j, w)
        self.at(self.local_to_true(self.S, T0 + self.Wl), "s_wend", w)
        for j in range(m):
            self.at(self.local_to_true(self.R[j], T0 + self.Wl), "r_wend", j, w)
        self.at(T0 + self.Wl - 1e-6, "next", w + 1)

    def dst_done(self):
        return len(self.dst.blocks(self.k, self.K)) >= self.K

    def run(self, tmax=3000.0):
        self.start_window(0)
        c = self.c
        while self.q:
            t, _, kind, a = heapq.heappop(self.q)
            if t > tmax:
                break
            if kind == "next":
                if not self.dst_done():
                    self.start_window(a[0])
            elif kind == "s_data":
                i, w = a
                g = i % 2
                p_s = None
                for attempt in range(2):                             # se tutto cio' che manca e' gia' stato mandato e nessuna HAVE ha risposto, si ricomincia il giro
                    for p in range(self.K):
                        j = self.owner[p]
                        if j >= 0 and self.group[j] == g and j in self.alive and p not in self.s_know[j] and (p, j) not in self.sent_s:
                            p_s = p
                            break
                    if p_s is not None:
                        break
                    self.sent_s = {x for x in self.sent_s if self.group[x[1]] != g or x[0] in self.s_know[x[1]]}
                if p_s is not None:
                    self.sent_s.add((p_s, self.owner[p_s]))
                    payload = self.obj[p_s * self.k * pi.PIECE:(p_s + 1) * self.k * pi.PIECE]
                    raw = imf.enc_data(0x5100, p_s * self.k, payload, imf.F_LAST_OBJECT if (p_s + 1) * self.k >= self.npieces else 0, widx=i)
                    self.send(self.S, raw, t, [(self.R[j], c.m_sr, j) for j in range(self.m) if self.group[j] == g])
            elif kind == "s_ctl":
                if self.rev_left > 0:                          # dopo un cambio il GRUPPO si ripete per tre finestre (un relay che lo perde lo sente dopo)
                    self.rev_left -= 1
                    members = [("IZ5R%02d" % x, fm.ADMIT if x in self.alive else fm.EXCLUDE, x) for x in range(self.m)]
                    raw = fm.enc_group(0xBEEF, 1, RUNG, self.K, self.k * pi.PIECE, 0, 0, members, mode=fm.MODE_PINGPONG, guard_ms=int(GUARD * 1000), rev=self.rev)
                    self.send(self.S, raw, t, [(self.R[j], c.m_sr, j) for j in range(self.m)])
            elif kind == "r_data":
                j, i, w = a
                if self.dead(j, t):
                    continue
                g = i % 2
                mem = [x for x in self.ralive[j] if self.group[x] != g]
                if not mem or mem[(i // 2) % len(mem)] != j:
                    continue
                held = self.rel[j].held(self.K)
                cand = [p for p in sorted(held) if self.rowner[j][p] == j and p not in self.r_know[j]]
                ps = [p for p in cand if (p, j) not in self.sent_r[j]]
                if not ps and cand:                                  # tutto mandato e nessuno STATUS ha confermato: nuovo giro
                    self.sent_r[j].clear()
                    ps = cand
                last = i == WINDOW - 1
                if ps:
                    self.sent_r[j].add((ps[0], j))
                    raw = self.rel[j].block_frame(ps[0], imf.F_LAST_WINDOW if last else 0, i)
                elif last:
                    raw = imf.enc_data(self.rel[j].sess_d, 0, b"", imf.F_LAST_WINDOW, widx=i)        # frame vuoto: serve solo a far partire lo STATUS di D
                else:
                    continue
                self.send(self.R[j], raw, t, [(self.Dst, c.m_rd, None)])
            elif kind == "r_have":
                j, w = a
                if self.dead(j, t):
                    continue
                raw = self.rel[j].have_frame(0xBEEF, self.rrev[j], lambda b: self.rowner[j][b], self.K)
                self.send(self.R[j], raw, t, [(self.S, c.m_sr, None)])
            elif kind == "s_wend":
                changed = False
                for j in range(self.m):                              # chi ha mandato la HAVE ha aggiornato cio' che S sa: si riparte da zero per lui
                    if j not in self.alive:
                        continue
                    if self.have_heard[j]:
                        self.sent_s = {x for x in self.sent_s if x[1] != j}
                        self.have_heard[j] = False
                        self.miss[j] = 0
                    else:
                        self.miss[j] += 1
                        if self.miss[j] >= 2:                        # due finestre senza HAVE: il ripetitore e' caduto
                            self.alive.remove(j)
                            changed = True
                if changed and self.alive:
                    self.rev += 1
                    self.rev_left = 3
                    self.owner = self.owners_for(self.alive)
                    self.sent_s.clear()
                    self.s_know = [set() for _ in range(self.m)]                       # valeva per i vecchi proprietari: si riparte dalle nuove HAVE
            elif kind == "r_wend":
                if self.dead(a[0], t):
                    continue
                if self.status_heard[a[0]]:
                    self.sent_r[a[0]].clear()
                    self.status_heard[a[0]] = False
            elif kind == "d_status":
                if self.dst.rx.have:
                    raw = self.dst.rx.status()
                    self.send(self.Dst, raw, t, [(self.R[j], c.m_rd, j) for j in range(self.m)])
            elif kind == "rx":
                st, raw, to, t0 = a
                for dest, margin, who in to:
                    if who is not None and self.dead(who, t):
                        continue
                    if self.busy(dest, t0, t):                              # una radio che trasmette non sente
                        self.collisions += 1
                        continue
                    if not c.hear(margin, len(raw)):
                        continue
                    self.deliver(dest, who, raw, t, t0)
                if self.t_done is None and self.dst_done():
                    self.t_done = t
                    return self.t_done
        return self.t_done

    def deliver(self, dest, who, raw, t, t0):
        if (raw[0] & 15) == 14:                                     # frame mesh: la HAVE di un ripetitore (S la attribuisce dallo slot) o il GRUPPO di S
            d = fm.decode(raw)
            if d and d.get("nome") == "GROUP" and dest is not self.S and dest is not self.Dst:
                j = who
                if d["rev"] > self.rrev[j]:
                    self.rrev[j] = d["rev"]
                    self.ralive[j] = [x for x in range(self.m) if d["members"][x][1] == fm.ADMIT]
                    self.rowner[j] = self.owners_for(self.ralive[j])
                return
            if dest is self.S and d and d.get("nome") == "HAVE":
                local = t0 + self.S.off
                w = int(local // self.Wl)
                j = int(round((local - (w * self.Wl + self.H + WINDOW * self.L)) / self.H))
                if 0 <= j < self.m:
                    self.have_heard[j] = True                                  # e' vivo
                    if d["rev"] == self.rev:                                   # se segue un GRUPPO vecchio i suoi blocchi di competenza non sono quelli di S: la HAVE non si legge
                        self.s_know[j] = fm.have_unpack(d["base"], d["bitmap"], self.K, lambda b, j=j: self.owner[b] == j)
            return
        d = imf.decode(raw)
        if d is None:
            return
        if dest is self.Dst:
            self.dst.on_frame(raw, -100.0, 5.0, t)
            if d["tipo"] == T["DATA"] and d["flags"] & imf.F_LAST_WINDOW:
                self.at(t + GUARD + self.m * self.H, "d_status")
        elif dest is not self.S:
            j = who
            if d["tipo"] == T["DATA"]:
                self.rel[j].rx.on_frame(d, -100.0, 5.0, t, RUNG, False)
            elif d["tipo"] == T["STATUS"]:
                self.r_know[j] = srf.status_blocks(d, self.k, self.K)
                self.status_heard[j] = True


def run(m, m_sr, m_rd, size, seed, spread, guard=GUARD, fail=None):
    rng = random.Random(seed * 31 + 7)
    offsets = [rng.uniform(-spread, spread) for _ in range(m + 1)]
    sim = Sim(m, m_sr, m_rd, size, seed, offsets, guard, fail=fail)
    t = sim.run()
    h = sim.dst.rx.have
    ok = t is not None and b"".join(x for x in h if x is not None)[:size] == sim.obj
    return t, ok, sim


if __name__ == "__main__":
    import statistics
    size = 5000
    print("Ping-pong a orologio, stazioni indipendenti: %d B, R%d. Tempo fino a D (solo la fase dei dati) e riuscite, al variare dello scarto d'orologio (+-)" % (size, RUNG))
    for m, msr in ((3, 6.0), (4, 6.0), (3, 3.0), (4, 3.0)):
        row = []
        for spread in (0.005, 0.05, 0.3, 0.6):
            res = [run(m, msr, msr, size, s, spread) for s in range(1, 21)]
            ts = [r[0] for r in res if r[1]]
            row.append("%d ms: %s %d%%" % (spread * 1000, pi.fmt_time(statistics.median(ts)) if ts else "-", 100 * len(ts) // len(res)))
        base = [srf.ping_pong_frame(sr.Ctx(m, msr, msr, None, size, 1000 + i), size) for i in range(10)]
        tb = statistics.median(r[0] - r[2]["t_setup"] for r in base if r[0])
        print("%d ripetitori, S-R e R-D %g dB: %s | omniscente %s" % (m, msr, " | ".join(row), pi.fmt_time(tb)))
