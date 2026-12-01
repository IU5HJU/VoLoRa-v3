#!/usr/bin/env python3
"""Studio (30/11/2026): due salti con RIPETITORI IN PARALLELO. Il mittente S e il destinatario D non si sentono; m ripetitori R0..Rm-1 sentono sia S sia D. Una frequenza, un frame per slot.
Confronta il Mesh di oggi con la sovrapposizione decisa dall'autore il 30/11/2026:
  due fasi   : fase 1 S manda a finestre di 16 frame finche' TUTTI i ripetitori hanno tutto (HAVE a slot dopo ogni finestra); fase 2 i ripetitori mandano a D a turno, i pezzi assegnati per
               posizione (selettiva coordinata), STATUS di D dopo ogni finestra;
  ping-pong  : i ripetitori sono in due gruppi (R_j nel gruppo j mod 2); nello slot t S manda un pezzo il cui ripetitore e' del gruppo che ASCOLTA (t mod 2) mentre UN ripetitore dell'altro
               gruppo manda a D un pezzo che ha gia': S e un ripetitore parlano insieme (TX e RX scambiati a ogni slot). Se il ripetitore che trasmette si sente da quello che ascolta con piu' di
               (margine S-R meno cattura) dB, il frame di S si perde lì (`incrocio`).
Perdite come negli altri studi (sigmoide sul margine + affievolimento 1,5 dB). STUDIO: nessuna misura. Uso: python3 tools/sim_ripetitori.py"""
import math
import os
import random
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import frame_mesh as fm  # noqa: E402
import protocollo_immagini as pi  # noqa: E402

RUNG = 9
WINDOW = 16
GUARD = 0.15
FADE = 1.5
CAPTURE = 6.0


def p_ok(margin, nbytes):
    return (1.0 / (1.0 + math.exp(-margin / 0.8))) ** (max(nbytes, 1) / 64.0)


def owners(K, m, group=None):
    """A ogni pezzo il suo ripetitore: i pezzi alternano i due gruppi (un turno ciascuno), dentro il gruppo ruotano i membri."""
    group = group or [j % 2 for j in range(m)]
    out = []
    for p in range(K):
        mem = [j for j in range(m) if group[j] == p % 2] or list(range(m))
        out.append(mem[(p // 2) % len(mem)])
    return out


class Ctx:
    def __init__(self, m, m_sr, m_rd, cross, size, seed, fail=None):
        self.fail = fail                                   # (indice del ripetitore, secondo in cui cade) oppure None
        self.groups = None                                 # gruppi 0/1 dei ripetitori (di base j % 2)
        self.cross_m = None                                # matrice dei margini fra ripetitori: cross_m[b][a] = margine con cui a sente b (None = non si sentono)
        self.cross_change = None                           # (secondo, nuovo valore scalare di incrocio): la copertura compare a meta' invio
        self.overlap = None                                # sovrapposizione decisa dal GRUPPO all'inizio (None = la regola semplice sull'incrocio scalare)
        self.start_cost = 0.0                              # secondi spesi prima di cominciare (giro di ascolto)
        self.relisten_s = 0.0                              # costo di un nuovo giro di ascolto a meta' invio
        self.fallbacks = 0
        self.m, self.m_sr, self.m_rd, self.cross = m, m_sr, m_rd, cross
        self.rng = random.Random(seed)
        chunk = pi.chunk_size(RUNG)
        self.K = math.ceil(size / chunk)
        self.nb = chunk + pi.DATA_HEADER
        self.tf = pi.frame_airtime_s(RUNG, self.nb)
        self.ts = pi.frame_airtime_s(RUNG, 24) + GUARD
        self.frames = 0

    def cross_at(self, b, a, t):
        """Margine con cui il ripetitore `a` sente `b` all'istante t."""
        if self.cross_m is not None:
            return self.cross_m[b][a]
        if self.cross_change is not None and t >= self.cross_change[0]:
            return self.cross_change[1]
        return self.cross

    def dead(self, j, t):
        return self.fail is not None and self.fail[0] == j and t >= self.fail[1]

    def hear(self, margin, nbytes):
        return self.rng.random() < p_ok(margin + self.rng.gauss(0, FADE), nbytes)


def due_fasi(c, solo_parte=False):
    """solo_parte=False: ogni ripetitore riceve TUTTO l'oggetto (diversita': chi cade viene sostituito); True: ognuno riceve solo i pezzi che poi rilancia."""
    K, m = c.K, c.m
    own = owners(K, m)
    have = [set() for _ in range(m)]
    need = [set(range(K)) if not solo_parte else {p for p in range(K) if own[p] == j} for j in range(m)]
    t = 0.0
    while any(len(have[j] & need[j]) < len(need[j]) for j in range(m)):                       # fase 1
        todo = [p for p in range(K) if any(p in need[j] and p not in have[j] for j in range(m))][:WINDOW]
        for p in todo:
            for j, h in enumerate(have):
                if p in need[j] and c.hear(c.m_sr, c.nb):
                    h.add(p)
            c.frames += 1
        t += len(todo) * c.tf + m * c.ts + GUARD
        # i HAVE dei ripetitori possono perdersi: il mittente li ripetera' (semplificazione: si perde il giro con probabilita' di un HAVE)
        if any(not c.hear(c.m_sr, 24) for _ in range(m)):
            t += 0.0
        if t > 20000:
            return None, c.frames
    dst = set()
    believed_dead = set()
    while len(dst) < K:                                        # fase 2: pezzi mancanti assegnati per posizione fra i ripetitori
        miss = [p for p in range(K) if p not in dst]
        win = miss[:WINDOW]
        got = []
        alive_b = [j for j in range(m) if j not in believed_dead]
        for i, p in enumerate(win):
            c.frames += 1
            j = alive_b[i % len(alive_b)]
            if c.dead(j, t + i * c.tf):
                continue                                       # il ripetitore caduto non trasmette: gli altri se ne accorgono dal turno vuoto e lo escludono
            if c.hear(c.m_rd, c.nb):
                got.append(p)
        if c.fail is not None and c.dead(c.fail[0], t + len(win) * c.tf):
            believed_dead.add(c.fail[0])
        t += len(win) * c.tf
        if c.hear(c.m_rd, 24):                                 # STATUS di D sentito dai ripetitori (se perso si ripete la finestra)
            dst.update(got)
        t += c.ts + GUARD
        if t > 20000:
            return None, c.frames
    return t, c.frames


def owners_dyn(K, m, alive, group, s_know):
    """Proprietario di ogni pezzo fra i ripetitori ancora vivi: di preferenza uno del gruppo del pezzo che lo ha gia' (riserva nel gruppo), poi uno del gruppo, poi un altro che lo ha."""
    out = []
    for p in range(K):
        g = p % 2
        c1 = [j for j in alive if group[j] == g and p in s_know[j]]
        c2 = [j for j in alive if group[j] == g]
        c3 = [j for j in alive if p in s_know[j]]
        cand = c1 or c2 or c3 or list(alive)
        out.append(cand[(p // 2) % len(cand)] if cand else -1)
    return out


def ping_pong(c):
    K, m = c.K, c.m
    have = [set() for _ in range(m)]
    s_know = [set() for _ in range(m)]       # cio' che il mittente sa che ogni ripetitore ha (dagli HAVE)
    dst, r_know = set(), set()                # D: pezzi che ha; r_know: pezzi che i ripetitori sanno che D ha (dallo STATUS)
    sent_s, sent_r = set(), set()             # tentati nella finestra corrente
    t, slot_in_win = c.start_cost, 0
    rr = [0, 0]                               # turno fra i ripetitori di ciascun gruppo
    group = list(c.groups) if c.groups is not None else [j % 2 for j in range(m)]
    alive_b = set(range(m))                   # i ripetitori che il GRUPPO crede vivi
    miss = [0] * m
    owner = owners_dyn(K, m, sorted(alive_b), group, s_know)
    steps, idle = 0, 0
    overlap = c.overlap if c.overlap is not None else (c.cross is None or c.cross <= c.m_sr - CAPTURE)      # decisione del GRUPPO (dal grafo di ascolto); di base la regola semplice sull'incrocio
    win_sent, win_heard = [0] * m, [0] * m
    bad_windows, windows_done, fallback_at = 0, 0, None
    while len(dst) < K:
        steps += 1
        if steps > 40000 or not alive_b:
            return None, c.frames
        a = slot_in_win % 2                   # gruppo che ascolta S in questo slot
        p_s = None
        for p in range(K):
            j = owner[p]
            if j >= 0 and group[j] == a and p not in s_know[j] and (p, j) not in sent_s:
                p_s = p
                break
        tx = None
        cand = [j for j in sorted(alive_b) if group[j] != a]
        for k in range(len(cand)):
            j = cand[(rr[1 - a] + k) % len(cand)]
            ps = [p for p in sorted(have[j]) if owner[p] == j and p not in r_know and (p, j) not in sent_r]
            if ps:
                tx = (j, ps[0])
                rr[1 - a] = (rr[1 - a] + k + 1) % len(cand)
                break
        if not overlap and p_s is not None and tx is not None:
            if slot_in_win % 4 < 2:
                tx = None
            else:
                p_s = None
        tx_real = tx is not None and not c.dead(tx[0], t)          # il ripetitore caduto non trasmette (il GRUPPO non lo sa ancora)
        if p_s is not None:
            c.frames += 1
            sent_s.add((p_s, owner[p_s]))
            for j in range(m):
                if group[j] != a or c.dead(j, t):
                    continue
                win_sent[j] += 1
                if tx_real and overlap:
                    x = c.cross_at(tx[0], j, t)
                    if x is not None and x > c.m_sr - CAPTURE:
                        continue                                   # il ripetitore che trasmette a D copre il frame di S: perso
                if c.hear(c.m_sr, c.nb):
                    have[j].add(p_s)
                    win_heard[j] += 1
        if tx is not None:
            sent_r.add((tx[1], tx[0]))
            if tx_real:
                c.frames += 1
                if c.hear(c.m_rd, c.nb):
                    dst.add(tx[1])
        t += c.tf
        slot_in_win += 1
        idle = idle + 1 if (p_s is None and tx is None) else 0
        if slot_in_win >= WINDOW or idle >= 2:
            # STATUS: HAVE di ogni ripetitore vivo al mittente (m slot) e STATUS di D (1 slot); chi non risponde per 2 finestre e' dichiarato caduto
            changed = False
            for j in range(m):
                if j not in alive_b:
                    continue
                if not c.dead(j, t) and c.hear(c.m_sr, 24):
                    # il ripetitore manda una vera HAVE (18 byte): base, mappa a 64 blocchi; il mittente la decodifica con la sua conoscenza della competenza
                    base, bm = fm.have_pack(have[j], lambda b, j=j: owner[b] == j, K)
                    d = fm.decode(fm.enc_have(0xBEEF, 0, base, bm))
                    s_know[j] = fm.have_unpack(d["base"], d["bitmap"], K, lambda b, j=j: owner[b] == j)
                    miss[j] = 0
                else:
                    miss[j] += 1
                    if miss[j] >= 2:
                        alive_b.discard(j)
                        changed = True
            if c.hear(c.m_rd, 24):
                r_know = set(dst)
            t += (m + 1) * c.ts + GUARD
            windows_done += 1
            # la perdita dei frame di S ai ripetitori (campo della HAVE): con la sovrapposizione accesa, due finestre di fila oltre il 20 % = copertura fra ripetitori -> due fasi
            lost = [1.0 - win_heard[j] / win_sent[j] for j in range(m) if win_sent[j] > 0 and j in alive_b]
            if overlap:
                bad_windows = bad_windows + 1 if lost and sum(lost) / len(lost) > 0.20 else 0
                if bad_windows >= 2:
                    overlap, bad_windows, fallback_at = False, 0, windows_done
                    c.fallbacks += 1
                    t += c.ts                                        # GRUPPO con revisione + 1 e modalita' due fasi
            elif fallback_at is not None and windows_done - fallback_at >= 8 and c.relisten_s > 0:
                t += c.relisten_s                                    # nuovo giro di ascolto: il grafo e' ancora quello?
                fallback_at = windows_done
                cover = any((c.cross_at(b, a, t) is not None and c.cross_at(b, a, t) > c.m_sr - CAPTURE - 3.0) for a in range(m) for b in range(m) if a != b and group[a] != group[b])
                if not cover:
                    overlap = True                                   # isteresi: rientra solo con 3 dB di margine in piu'
            win_sent, win_heard = [0] * m, [0] * m
            if changed:
                owner = owners_dyn(K, m, sorted(alive_b), group, s_know)       # il GRUPPO riassegna i pezzi (un frame di aggiornamento)
                t += c.ts
            sent_s.clear()
            sent_r.clear()
            slot_in_win = 0
            idle = 0
    return t + 0.0, c.frames


def run(f, m, m_sr, m_rd, cross, size, trials, seed=1, fail_at=None):
    """fail_at: secondo in cui cade un ripetitore (a caso fra quelli presenti, scelto per prova); None = nessuna caduta."""
    res = []
    for i in range(trials):
        fl = None if fail_at is None else (random.Random(seed * 77 + i).randrange(m), fail_at)
        res.append(f(Ctx(m, m_sr, m_rd, cross, size, seed * 1000 + i, fail=fl)))
    ok = [r for r in res if r[0] is not None]
    return (statistics.median(r[0] for r in ok) if ok else None), (statistics.mean(r[1] for r in res)), len(ok) / trials


def table(size=5000, trials=30):
    print("Due salti con ripetitori in parallelo (S e D non si sentono): oggetto %d B, R%d (frame %.2f s), %d prove per caso. Tempo fino a D.\n" % (size, RUNG, pi.frame_airtime_s(RUNG, pi.chunk_size(RUNG) + pi.DATA_HEADER), trials))
    print("%-34s %-16s %-26s %-26s %-26s %s" % ("caso", "ripetitori", "due fasi, tutto a tutti", "due fasi, solo la parte", "ping-pong (sovrapposto)", "ping-pong / solo parte"))
    for (msr, mrd) in ((6.0, 6.0), (3.0, 3.0), (6.0, 3.0)):
        for cross, cname in ((None, "separati (non si sentono)"), (msr, "vicini (si sentono quanto S)")):
            for m in (2, 3, 4):
                a = run(due_fasi, m, msr, mrd, cross, size, trials)
                a2 = run(lambda c: due_fasi(c, True), m, msr, mrd, cross, size, trials)
                b = run(ping_pong, m, msr, mrd, cross, size, trials)
                fa = "%s, %.0f fr, %d %%" % (pi.fmt_time(a[0]), a[1], 100 * a[2]) if a[0] else "-"
                fb = "%s, %.0f fr, %d %%" % (pi.fmt_time(b[0]), b[1], 100 * b[2]) if b[0] else "-"
                fa2 = "%s, %.0f fr, %d %%" % (pi.fmt_time(a2[0]), a2[1], 100 * a2[2]) if a2[0] else "-"
                ratio = ("%.2f" % (b[0] / a2[0])) if a2[0] and b[0] else "-"
                print("%-34s %-16s %-26s %-26s %-26s %s" % ("S-R %.0f dB, R-D %.0f dB, %s" % (msr, mrd, cname.split(" ")[0]), "%d ripetitori" % m, fa, fa2, fb, ratio))
        print()


if __name__ == "__main__":
    table()
