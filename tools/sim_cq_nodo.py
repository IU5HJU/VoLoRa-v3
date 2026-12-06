"""Simulatore del CQ di immagini con un nodo come ALLEATO (06/12/2026, Road10; decisioni dell'autore: il nodo e' partecipante con il suo slot e RIPETE NELLO SLOT DEI MANCANTI i pezzi che le mobili
deboli o nascoste non hanno; non conserva nulla; smette appena tutti i partecipanti hanno tutto o sono usciti; chi arriva dopo e' ignorato; il gradino si sceglie sul peggiore all'inizio e puo' solo scendere).
Con la modalita' "via nodo": la mobile manda l'oggetto al nodo (punto-punto, il nodo lo memorizza) e il nodo lo trasmette UNA volta in CQ a chi e' in ascolto (nessuna ripetizione in differita).

MODELLO ASTRATTO a finestre, non a frame veri: livelli fissi (piu' una deriva lineare e un po' di rumore per le mobili che si muovono), perdita per frame in funzione del margine rispetto alla sensibilita' del gradino,
tempi dei gradini da protocollo_immagini (tempo in aria, pezzi per frame), incontro a slot con costo fisso (stimato dal simulatore a frame veri: 24-60 s). NESSUNA MISURA SU SCHEDE.
    python3 tools/sim_cq_nodo.py
"""
import math
import os
import random
import statistics
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import protocollo_immagini as pi  # noqa: E402

CHIP = "SX1278"
WINDOW_FRAMES = 16                 # frame DATA per finestra (poi STATUS a slot)
MEETING_BASE_S = 28.0              # HELLO a giri, OFFER, MODE-SET e PROBE: l'incontro a slot costa 24-60 s nel simulatore a frame veri
MEETING_PER_STATION_S = 4.0
RELAY_HELLO_S = 8.0                # un giro in piu' se il nodo ripete l'HELLO per chi non sente il mittente
SLOT_S = 0.6                       # STATUS di un partecipante e guardia
MARGIN_OK_DB = 6.0                 # il gradino si sceglie dove il piu' debole ha almeno questo margine
MIN_DB = 3.0                       # sotto questo margine a ogni gradino lento una stazione non entra
SILENT_WINDOWS = 3                 # chi non risponde per tante finestre esce
BUDGET_S = 1800.0
DEFAULT_SIZE = 5000


def margin(level, rung):
    return level - pi.sensitivity_dbm(rung)


def loss_prob(m):
    if m >= 6:
        return 0.03
    if m >= 3:
        return 0.12
    if m >= 0:
        return 0.40
    if m >= -3:
        return 0.80
    return 0.98


def frame_bytes(rung):
    return pi.chunk_size(rung, CHIP)


def frame_time(rung):
    return pi.frame_airtime_s(rung, frame_bytes(rung) + pi.DATA_HEADER)


class Sta:
    def __init__(self, name, lvl_a, lvl_n=None, drift_a=0.0, drift_n=0.0):
        self.name, self.base_a, self.base_n = name, lvl_a, lvl_n
        self.drift_a, self.drift_n = drift_a, drift_n      # dB al minuto (negativo = si allontana)
        self.have = set()
        self.silent = 0
        self.out = False
        self.joined = False
        self.done_at = None

    def lvl_a(self, t, rng):
        return self.base_a + self.drift_a * t / 60.0 + rng.gauss(0, 1.0)

    def lvl_n(self, t, rng):
        return None if self.base_n is None else self.base_n + self.drift_n * t / 60.0 + rng.gauss(0, 1.0)


def pick_rung(stations, node_ok, rng, t=0.0):
    """Il gradino piu' veloce (R3..R14) dove ogni partecipante ha margine >= MARGIN_OK_DB dal mittente, o dal nodo se c'e' (e il mittente sente il nodo). Chi non regge nemmeno al gradino piu' lento resta fuori."""
    best = None
    members = [s for s in stations]
    for rung in range(3, 15):
        ok = True
        for s in members:
            ma = margin(s.lvl_a(t, rng), rung)
            mn = margin(s.lvl_n(t, rng), rung) if (node_ok and s.base_n is not None) else -99
            if max(ma, mn) < MARGIN_OK_DB:
                ok = False
                break
        if ok:
            return rung                      # R3 e' il piu' veloce, R14 il piu' lento: il primo che regge
    return best


def run_cq(stations, size=DEFAULT_SIZE, node=None, seed=0, rule="livelli"):
    """CQ del mittente A. `node` = None oppure dict(lvl_an=livello dell'A al nodo). Risultato: tempi, consegne, trasmissioni.
    `rule`: chi aiuta il nodo. "livelli" = chi lo sente almeno 3 dB meglio del mittente (serve conoscere i livelli); "persistenti" = la regola realizzabile nel firmware (src/node_store.h, CqAlly): i pezzi che
    mancano ancora dopo la finestra del mittente, e tutti quelli di chi non sente il mittente."""
    rng = random.Random(seed)
    for s in stations:
        s.have, s.silent, s.out, s.joined, s.done_at = set(), 0, False, False, None
    n_piece_frames = math.ceil(size / frame_bytes(10))
    t = 0.0
    node_present = node is not None
    # chi partecipa: ascolta il mittente (margine >= MIN_DB al gradino piu' lento) oppure, se il nodo c'e', ascolta il nodo
    for s in stations:
        ma = margin(s.lvl_a(0, rng), 14)
        mn = margin(s.lvl_n(0, rng), 14) if (node_present and s.base_n is not None) else -99
        s.joined = max(ma, mn) >= MIN_DB
        s.out = not s.joined
    part = [s for s in stations if s.joined]
    hidden_relay = node_present and any(margin(s.lvl_a(0, rng), 14) < MIN_DB for s in part)
    t += MEETING_BASE_S + MEETING_PER_STATION_S * (len(part) + (1 if node_present else 0)) + (RELAY_HELLO_S if hidden_relay else 0.0)
    rung = pick_rung(part, node_present, rng) if part else None
    if rung is None:
        return dict(time=t, delivered=0, joined=len(part), n=len(stations), rung=None, a_air=0.0, n_air=0.0, n_idle_air=0.0, exited=len(part), tail_s=0.0)
    ft = frame_time(rung)
    k = max(1, pi.pieces_per_frame(rung, CHIP))
    pieces = math.ceil(size / pi.PIECE)
    frames_total = math.ceil(pieces / k)
    node_have = set()
    prev_missing = {}
    hidden = {s.name for s in part if margin(s.lvl_a(0, rng), 14) < MIN_DB}
    a_air = n_air = n_idle_air = 0.0
    last_status_end = t
    node_heard_a = 0.0
    if node_present:
        node_heard_a = margin(node["lvl_an"], rung)
    exited = 0
    while t < BUDGET_S:
        missing_by = {s.name: [f for f in range(frames_total) if f not in s.have] for s in part if not s.out}
        if all(not m for m in missing_by.values()):
            break
        if not missing_by:
            break
        # finestra del mittente: l'unione dei mancanti (al primo giro tutto)
        union = sorted(set(f for m in missing_by.values() for f in m))[:WINDOW_FRAMES]
        for f in union:
            t += ft
            a_air += ft
            if node_present and rng.random() > loss_prob(node_heard_a):
                node_have.add(f)
            for s in part:
                if s.out:
                    continue
                if rng.random() > loss_prob(margin(s.lvl_a(t, rng), rung)):
                    s.have.add(f)
        # STATUS a slot
        n_slots = len([s for s in part if not s.out]) + (1 if node_present else 0)
        t += n_slots * SLOT_S
        for s in part:
            if s.out:
                continue
            m_a = margin(s.lvl_a(t, rng), rung)
            m_n = margin(s.lvl_n(t, rng), rung) if (node_present and s.base_n is not None) else -99
            heard = rng.random() > loss_prob(max(m_a, m_n)) if len(s.have) < frames_total else True
            if len(s.have) >= frames_total:
                if s.done_at is None:
                    s.done_at = t
                continue
            if not heard:
                s.silent += 1
                if s.silent >= SILENT_WINDOWS:
                    s.out = True
                    exited += 1
            else:
                s.silent = 0
        # turno del nodo: ripete nello slot dei mancanti, solo per chi lo sente meglio del mittente e solo i pezzi che ha
        if node_present:
            if rule == "persistenti":
                helped = [s for s in part if not s.out and len(s.have) < frames_total and s.base_n is not None]
                want_set = set()
                for s in helped:
                    miss = {f for f in range(frames_total) if f not in s.have}
                    keep = miss if s.name in hidden else (miss & prev_missing.get(s.name, set()))
                    want_set |= {f for f in keep if f in node_have}
                want = sorted(want_set)[:WINDOW_FRAMES]
                for s in part:
                    prev_missing[s.name] = {f for f in range(frames_total) if f not in s.have}
            else:
                helped = [s for s in part if not s.out and len(s.have) < frames_total and s.base_n is not None
                          and margin(s.lvl_n(t, rng), rung) >= margin(s.lvl_a(t, rng), rung) + 3.0]
                want = sorted(set(f for s in helped for f in range(frames_total) if f not in s.have and f in node_have))[:WINDOW_FRAMES]
            if not want:
                n_idle_air += 0.0                     # niente da dare: il nodo tace
            for f in want:
                t += ft
                n_air += ft
                for s in helped:
                    if rng.random() > loss_prob(margin(s.lvl_n(t, rng), rung)):
                        s.have.add(f)
            if want:
                t += n_slots * SLOT_S
        last_status_end = t
        if all(s.out or len(s.have) >= frames_total for s in part):
            break
    delivered = sum(1 for s in part if len(s.have) >= frames_total)
    return dict(time=t, delivered=delivered, joined=len(part), n=len(stations), rung=rung, a_air=a_air, n_air=n_air, n_idle_air=n_idle_air, exited=exited, tail_s=t - last_status_end)


def run_via_node(stations, lvl_an, size=DEFAULT_SIZE, seed=0):
    """CQ via nodo: A manda l'oggetto al nodo (punto-punto, il nodo lo memorizza), poi il nodo lo trasmette UNA volta in CQ. Il livello delle mobili e' quello dal nodo."""
    rng = random.Random(seed)
    # tratto A -> nodo, punto-punto: gradino piu' veloce con margine >= 6 dB
    r_an = None
    for rung in range(3, 15):
        if margin(lvl_an, rung) >= MARGIN_OK_DB:
            r_an = rung
            break
    if r_an is None:
        return dict(time=BUDGET_S, delivered=0, joined=0, n=len(stations), up_s=0.0, rung=None, exited=0, tail_s=0.0)
    up = 20.0 + pi.estimate_seconds(size, r_an, CHIP, loss=loss_prob(margin(lvl_an, r_an)))
    # tratto nodo -> CQ: il nodo e' il mittente, con i livelli dal nodo
    nodes = [Sta(s.name, s.base_n if s.base_n is not None else -150.0, None, s.drift_n) for s in stations]
    r = run_cq(nodes, size=size, node=None, seed=seed + 1)
    r["up_s"] = up
    r["time"] += up
    return r


def summarize(runs):
    full = [r for r in runs if r["delivered"] == r["n"]]
    served = statistics.mean(r["delivered"] for r in runs)
    return dict(served=served, all=len(full) / len(runs), time=statistics.median(r["time"] for r in runs),
                n_air=statistics.mean(r.get("n_air", 0.0) for r in runs), tail=max(r.get("tail_s", 0.0) for r in runs), exited=statistics.mean(r["exited"] for r in runs))


SCENARIOS = []


def scenario(name, n, build, lvl_an=-85.0, via=False):
    SCENARIOS.append((name, n, build, lvl_an, via))


def good(rng):
    return rng.uniform(-100, -90)


scenario("1) 4 mobili in ottima copertura del nodo (tutte forti)", 4, lambda r: [Sta("B%d" % i, r.uniform(-100, -90), r.uniform(-95, -85)) for i in range(4)])
scenario("2) 3 forti e 1 debole dal mittente (-122), buona dal nodo", 4, lambda r: [Sta("B%d" % i, r.uniform(-100, -90), r.uniform(-95, -85)) for i in range(3)] + [Sta("DEB", -122.0, -100.0)])
scenario("3) 3 forti e 1 NASCOSTA (non sente il mittente, sente il nodo)", 4, lambda r: [Sta("B%d" % i, r.uniform(-100, -90), r.uniform(-95, -85)) for i in range(3)] + [Sta("NAS", -150.0, -100.0)])
scenario("4) una mobile si allontana (-12 dB/min dal mittente, -3 dal nodo in alto)", 4, lambda r: [Sta("B%d" % i, r.uniform(-100, -90), r.uniform(-95, -85)) for i in range(3)] + [Sta("MOB", -110.0, -100.0, drift_a=-12.0, drift_n=-3.0)])
scenario("4b) una mobile esce di copertura (-40 dB/min da entrambi)", 4, lambda r: [Sta("B%d" % i, r.uniform(-100, -90), r.uniform(-95, -85)) for i in range(3)] + [Sta("USC", -105.0, -100.0, drift_a=-40.0, drift_n=-40.0)])
scenario("5) 8 mobili in copertura (2 deboli, 1 nascosta)", 8, lambda r: [Sta("B%d" % i, r.uniform(-100, -90), r.uniform(-95, -85)) for i in range(5)] + [Sta("DEB1", -121.0, -100.0), Sta("DEB2", -124.0, -102.0), Sta("NAS", -150.0, -101.0)])
scenario("6) mittente in posizione scarsa (-131 dalle mobili), nodo che le sente bene", 4, lambda r: [Sta("B%d" % i, r.uniform(-133, -129), r.uniform(-95, -85)) for i in range(4)], lvl_an=-88.0)


def main():
    seeds = range(1, 201)
    print("CQ di immagini con il nodo alleato: %d prove per scenario, oggetto %d B. MODELLO ASTRATTO, nessuna misura su schede." % (len(seeds), DEFAULT_SIZE))
    print("Deciso dall'autore (06/12/2026): il nodo ripete nello slot dei mancanti, non conserva nulla, smette a consegna completa, chi arriva dopo e' ignorato, il gradino sceglie sul peggiore.\n")
    hdr = "%-66s %-9s %6s %6s %9s %9s %7s"
    print(hdr % ("scenario / modo", "servite", "tutte", "mediana", "aria nodo", "uscite", "coda"))
    for name, n, build, lvl_an, _via in SCENARIOS:
        for label, node, via in (("senza nodo", None, False), ("con nodo alleato", dict(lvl_an=lvl_an), False), ("via nodo (CQ dal nodo)", None, True)):
            runs = []
            for sd in seeds:
                rng = random.Random(sd * 7919)
                st = build(rng)
                runs.append(run_via_node(st, lvl_an, seed=sd) if via else run_cq(st, node=node, seed=sd))
            s = summarize(runs)
            print("%-66s %-9s %6s %6s %9s %9.2f %6.1fs" % ((name if label == "senza nodo" else "") + " | " + label, "%.2f/%d" % (s["served"], n), "%.0f%%" % (100 * s["all"]), pi.fmt_time(s["time"]), pi.fmt_time(s["n_air"]) if s["n_air"] else "-", s["exited"], s["tail"]))
        print()


if __name__ == "__main__":
    main()
