#!/usr/bin/env python3
"""Simulatore dell'arbitro della radio del NODO fra voce V2 e dati V3 (05/12/2026, Road9 della roadmap del nodo, docs/roadmap-nodo-v3.md).
Il nodo ha UNA radio: o ascolta la voce V2 o fa i dati V3. Regole decise dall'autore: la voce ha SEMPRE la precedenza e non si interrompe mai; finestre dati di 10 s ogni 60 s annunciate nel beacon; dentro una
sessione di immagini 20 s di dati e poi 5 s di ascolto della voce. Qui: il traffico di voce e' un processo casuale di «over» (chi parla a turni), la sessione di dati ha un tempo di radio da fare (aria piu' negoziazione).
Si misura: quanta voce si perde (over cominciati mentre la radio era sui dati), quanto la voce fa aspettare i dati, e quanto dura una sessione rispetto al caso senza voce.
STUDIO: modello semplificato, nessuna misura su schede. Uso: python3 tools/sim_arbitro.py"""
import random

WINDOW_S, CADENCE_S = 10.0, 60.0          # finestra dati ogni cadenza (decisione del 05/12/2026)
BLOCK_S, PAUSE_S = 20.0, 5.0              # dentro una sessione: dati, poi ascolto della voce
NEGOTIATE_S = 8.0                         # incontro e scelta del gradino a R10 (HELLO 2 s, risposta 1,7 s, MODE-SET, PROBE)
MAX_SLIP_S = 30.0                         # una finestra che deve aspettare la voce slitta al massimo di tanto, poi si salta
GUARD_S = 1.0                             # pausa dopo la fine di una voce prima di passare ai dati


def make_voice(rate_per_h, horizon_s, rng, pause=(1.0, 4.0)):
    """Over di voce: (inizio, fine). Durata 3-15 s; fra un over e il successivo di un QSO 1-4 s, fra QSO esponenziale."""
    overs, t = [], 0.0
    mean_gap = 3600.0 / rate_per_h if rate_per_h > 0 else 1e12
    while t < horizon_s:
        t += rng.expovariate(1.0 / mean_gap)                        # inizio di un QSO
        for _ in range(rng.randint(1, 6)):
            d = rng.uniform(3, 15)
            overs.append((t, t + d))
            t += d + rng.uniform(*pause)
    return overs


class Arbiter:
    """Una radio, due compiti. `voice` e' la lista degli over; `heard_voice(t)` dice se a t c'e' una voce in corso che il nodo sta sentendo (cioe' la radio e' sulla voce)."""

    def __init__(self, voice, horizon_s, window=WINDOW_S, cadence=CADENCE_S, block=BLOCK_S, pause=PAUSE_S, quiet=0.0, max_slip=MAX_SLIP_S):
        self.max_slip = max_slip
        self.quiet = quiet                                          # la finestra si apre solo dopo `quiet` secondi di silenzio della voce (0 = a cadenza fissa)
        self.voice, self.horizon = voice, horizon_s
        self.window, self.cadence, self.block, self.pause = window, cadence, block, pause
        self.data_intervals = []                                    # (inizio, fine) in cui la radio e' sui dati
        self.slips = []
        self.skipped = 0

    def voice_busy_until(self, t):
        """Se a t un over e' in corso (e la radio e' sulla voce) ritorna la sua fine, altrimenti t."""
        for a, b in self.voice:
            if a <= t < b:
                return b
            if a > t:
                break
        return t

    def quiet_since(self, t):
        """Da quanti secondi la voce tace a t (0 se un over e' in corso)."""
        last_end = -1e9
        for a, b in self.voice:
            if a <= t < b:
                return 0.0
            if b <= t:
                last_end = b
            if a > t:
                break
        return t - last_end

    def run_windows(self):
        """Solo finestre a cadenza fissa, senza sessioni. Ritorna le finestre."""
        t = 0.0
        while t < self.horizon:
            start = t
            busy = self.voice_busy_until(start)
            if busy > start:
                start = busy + GUARD_S
            if self.quiet > 0:                                      # aspetta un silenzio abbastanza lungo (fine di un QSO), per non aprire la finestra in mezzo a uno scambio
                while self.quiet_since(start) < self.quiet and start - t <= self.max_slip:
                    start += 0.5
            slip = start - t
            if slip > self.max_slip:
                self.skipped += 1
                t += self.cadence
                continue
            self.slips.append(slip)
            self.data_intervals.append((start, start + self.window))
            t += self.cadence
        return self.data_intervals

    def run_session(self, t0, airtime_s):
        """Una sessione di immagini che comincia alla prima finestra dopo t0 e ha bisogno di `airtime_s` secondi di dati (oltre alla negoziazione). Ritorna (fine, secondi di dati usati, attese per la voce)."""
        t = t0
        need = airtime_s + NEGOTIATE_S
        waits = 0.0
        first = True
        while need > 1e-9 and t < self.horizon:
            busy = self.voice_busy_until(t)
            if busy > t:                                            # la voce non si interrompe: si aspetta la fine
                waits += busy + GUARD_S - t
                t = busy + GUARD_S
            span = self.window if first else self.block
            use = min(span, need)
            self.data_intervals.append((t, t + use))
            need -= use
            t += use
            first = False
            if need > 1e-9:
                t += self.pause                                     # ascolto della voce
        return t, airtime_s + NEGOTIATE_S - max(need, 0), waits


def lost_voice(voice, data_intervals):
    """Per ogni over: secondi di voce che il nodo non ha sentito perche' la radio era sui dati. Ritorna (secondi persi, secondi totali, over persi del tutto, over toccati)."""
    lost = total = 0.0
    all_lost = touched = 0
    for a, b in voice:
        total += b - a
        miss = 0.0
        for x, y in data_intervals:
            if y <= a:
                continue
            if x >= b:
                break
            miss += min(b, y) - max(a, x)
        lost += miss
        touched += miss > 0
        all_lost += miss >= (b - a) - 1e-9
    return lost, total, all_lost, touched


def windows_only(rate_per_h, seed, hours=6, window=WINDOW_S, cadence=CADENCE_S, quiet=0.0, max_slip=MAX_SLIP_S, pause=(1.0, 4.0)):
    rng = random.Random(seed)
    h = hours * 3600.0
    voice = make_voice(rate_per_h, h, rng, pause)
    ar = Arbiter(voice, h, window, cadence, quiet=quiet, max_slip=max_slip)
    ar.run_windows()
    lost, total, al, touched = lost_voice(voice, ar.data_intervals)
    return dict(voice_total=total, voice_lost=lost, over=len(voice), over_lost=al, over_touched=touched, slips=ar.slips, skipped=ar.skipped, data_s=sum(y - x for x, y in ar.data_intervals))


def session(rate_per_h, seed, airtime_s=120.0, hours=6, start_s=600.0, window=WINDOW_S, cadence=CADENCE_S, block=BLOCK_S, pause=PAUSE_S):
    rng = random.Random(seed)
    h = hours * 3600.0
    voice = make_voice(rate_per_h, h, rng)
    ar = Arbiter(voice, h, window, cadence, block, pause)
    # la sessione parte alla prima finestra annunciata dopo start_s
    t0 = (int(start_s // cadence) + 1) * cadence
    end, used, waits = ar.run_session(t0, airtime_s)
    lost, total, al, touched = lost_voice(voice, ar.data_intervals)
    return dict(duration=end - t0, ideal=airtime_s + NEGOTIATE_S, waits=waits, voice_lost=lost, voice_total=total, over_lost=al, over_touched=touched, over=len(voice), start_wait=t0 - start_s)


def main():
    print("Arbitro del nodo: voce V2 sempre in precedenza, finestre dati 10 s ogni 60 s, sessioni a blocchi di 20 s + 5 s di voce")
    print("\n1) Solo finestre (6 ore, media di 20 prove): voce persa e finestre slittate, secondo il traffico di voce")
    print("%-14s %12s %12s %12s %14s %12s" % ("over/ora", "voce persa", "over toccati", "slittate", "slittam. max", "saltate"))
    for rate in (2, 6, 20, 60):
        rs = [windows_only(rate, s) for s in range(1, 21)]
        vl = sum(r["voice_lost"] for r in rs) / max(1e-9, sum(r["voice_total"] for r in rs))
        tc = sum(r["over_touched"] for r in rs) / max(1, sum(r["over"] for r in rs))
        sl = [x for r in rs for x in r["slips"]]
        print("%-14s %11.2f%% %11.1f%% %11.1f%% %12.1f s %11d" % (rate, 100 * vl, 100 * tc, 100 * sum(1 for x in sl if x > 0) / max(1, len(sl)), max(sl), sum(r["skipped"] for r in rs)))
    print("\n2) Cadenze a confronto a 20 over all'ora (finestra 10 s): voce persa e quota di tempo ai dati")
    for cad in (30, 60, 120):
        rs = [windows_only(20, s, cadence=cad) for s in range(1, 21)]
        vl = sum(r["voice_lost"] for r in rs) / sum(r["voice_total"] for r in rs)
        dt = sum(r["data_s"] for r in rs) / (20 * 6 * 3600.0)
        print("  cadenza %3d s: voce persa %.2f%%, tempo ai dati %.1f%%" % (cad, 100 * vl, 100 * dt))
    print("\n2b) Regola del silenzio: la finestra si apre solo dopo N s senza voce (cadenza 60 s, finestra 10 s; slittamento massimo 60 s, poi la finestra si salta)")
    print("%-34s %10s %10s %12s %12s %12s" % ("over/ora, silenzio richiesto", "voce persa", "saltate", "slitt. medio", "slitt. max", "tempo dati"))
    for rate in (6, 20, 60):
        for q in (0, 5, 30):
            rs = [windows_only(rate, s, quiet=q, max_slip=60.0) for s in range(1, 21)]
            vl = sum(r["voice_lost"] for r in rs) / sum(r["voice_total"] for r in rs)
            sl = [x for r in rs for x in r["slips"]] or [0.0]
            nw = sum(len(r["slips"]) + r["skipped"] for r in rs)
            dt = sum(r["data_s"] for r in rs) / (rate * 0 + 20 * 6 * 3600.0)
            print("%-34s %9.2f%% %9.1f%% %10.1f s %10.1f s %10.1f%%" % ("%d over/ora, silenzio %d s" % (rate, q), 100 * vl, 100 * sum(r["skipped"] for r in rs) / nw, sum(sl) / len(sl), max(sl), 100 * dt))
    print("\n2c) Pause naturali di un QSO piu' lunghe (3-25 s fra un passaggio e l'altro, come dice l'autore): 5 s di silenzio non bastano piu', 30 s si")
    print("%-34s %10s %10s %12s %12s %12s" % ("over/ora, silenzio richiesto", "voce persa", "saltate", "slitt. medio", "slitt. max", "tempo dati"))
    for rate in (6, 20, 60):
        for q in (0, 5, 30):
            rs = [windows_only(rate, s, quiet=q, max_slip=60.0, pause=(3.0, 25.0)) for s in range(1, 21)]
            vl = sum(r["voice_lost"] for r in rs) / sum(r["voice_total"] for r in rs)
            sl = [x for r in rs for x in r["slips"]] or [0.0]
            nw = sum(len(r["slips"]) + r["skipped"] for r in rs)
            dt = sum(r["data_s"] for r in rs) / (20 * 6 * 3600.0)
            print("%-34s %9.2f%% %9.1f%% %10.1f s %10.1f s %10.1f%%" % ("%d over/ora, silenzio %d s" % (rate, q), 100 * vl, 100 * sum(r["skipped"] for r in rs) / nw, sum(sl) / len(sl), max(sl), 100 * dt))
    print("\n3) Una sessione di immagini da 120 s di radio (media di 20 prove, voce 20 over/ora): quanto dura")
    print("%-26s %12s %14s %12s %12s" % ("regola", "durata", "senza voce", "attese voce", "voce persa"))
    for name, kw in (("20 s dati + 5 s voce", {}), ("30 s dati + 10 s voce", dict(block=30.0, pause=10.0)), ("10 s dati + 5 s voce", dict(block=10.0, pause=5.0))):
        rs = [session(20, s, **kw) for s in range(1, 21)]
        dur = sum(r["duration"] for r in rs) / len(rs)
        ideal = rs[0]["ideal"] + (len(range(int((120 + NEGOTIATE_S - WINDOW_S) // kw.get("block", BLOCK_S)) + 1)) * kw.get("pause", PAUSE_S))
        wt = sum(r["waits"] for r in rs) / len(rs)
        vl = sum(r["voice_lost"] for r in rs) / max(1e-9, sum(r["voice_total"] for r in rs))
        print("%-26s %10.0f s %12.0f s %10.0f s %10.3f%%" % (name, dur, ideal, wt, 100 * vl))
    print("\nAttesa di una mobile che chiama: con l'annuncio nel beacon al massimo %.0f s (media %.0f s); senza annuncio un HELLO ogni 5 s per tutto il tempo." % (CADENCE_S, CADENCE_S / 2))


if __name__ == "__main__":
    main()
