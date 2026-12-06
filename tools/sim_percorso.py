#!/usr/bin/env python3
"""Simulatore del PERCORSO COMPLETO di un oggetto (immagine, testo, piccolo file) dalla mobile mittente alla mobile destinataria attraverso i due nodi (06/12/2026, Road12 della roadmap del nodo, docs/roadmap-nodo-v3.md).
   mobile A -> nodo NA (riceve e conserva sulla SD) -> [reflector V3 oppure radio V3 oppure 2,4 GHz] -> nodo NB (conserva) -> richiesta a B -> B scarica da NB -> conferma ad A.
Decisioni dell'autore: i nodi ricordano chi hanno sentito (rubrica dei sentiti); senza Internet i due nodi provano a comunicare fra loro con il protocollo V3 (e via 2,4 GHz se in ottima copertura); se non ci riescono
l'oggetto resta nel nodo e si ritenta quando il destinatario viene risentito (o si rivolge al nodo); scadenza 7 giorni; conferma al mittente. TENTATIVI A SCALARE (06/12/2026): 6 tentativi ogni 10 minuti, poi gli
intervalli raddoppiano (20, 40, 80, 160, 320, 640 minuti) fino a UNO OGNI 24 ORE; in piu' un tentativo SUBITO quando succede qualcosa (il destinatario si fa sentire, Internet torna, il nodo vicino si fa sentire).
MODELLO ASTRATTO: nessun frame ne' radio, solo probabilita' per tentativo e processi casuali di ascolto. STUDIO: nessuna misura su schede. Uso: python3 tools/sim_percorso.py"""
import heapq
import random
import statistics

DAY = 86400.0
EXPIRY_S = 7 * DAY                       # scadenza degli oggetti sulla SD
FIRST_SERIES, FIRST_GAP_S = 6, 600.0     # i primi 6 tentativi ogni 10 minuti
MAX_GAP_S = DAY                          # poi intervalli crescenti fino a uno al giorno
REFLECTOR_MEMORY_S = 600.0               # il reflector ricorda chi un nodo ha sentito per 10 minuti
ASK_AGAIN_S = 600.0                      # se la destinataria dice NO (o non risponde) la richiesta si ripete dopo 10 minuti, se la si sente ancora


def attempt_gaps(scale=True):
    """Intervalli prima di ogni tentativo dopo il primo, in secondi: con `scale` a scalare fino a 24 ore, altrimenti sempre 10 minuti (la proposta scartata dall'autore)."""
    def gen():
        n = 0
        gap = FIRST_GAP_S
        while True:
            if not scale:
                yield FIRST_GAP_S
                continue
            if n < FIRST_SERIES - 1:
                yield FIRST_GAP_S
            else:
                gap = min(gap * 2, MAX_GAP_S)
                yield gap
            n += 1
    return gen()


def attempt_times(horizon_s, scale=True):
    t, out = 0.0, [0.0]
    for g in attempt_gaps(scale):
        t += g
        if t > horizon_s:
            break
        out.append(t)
    return out


class Config:
    def __init__(self, **kw):
        self.scale = True                  # tentativi a scalare (False: ogni 10 minuti)
        self.event_triggers = True         # un tentativo subito quando il destinatario si fa sentire, torna Internet, ecc.
        self.net = lambda t: True          # Internet disponibile a entrambi i nodi
        self.p_net = 0.99                  # un invio tramite reflector riesce
        self.p_radio = 0.0                 # un tentativo diretto fra i due nodi in radio (protocollo V3) riesce
        self.p_24 = 0.0                    # un tentativo via 2,4 GHz riesce (solo se i nodi sono in ottima copertura)
        self.p_up = 0.97                   # la mobile mittente riesce a depositare nel suo nodo
        self.p_req = 0.97                  # la richiesta in voce alla destinataria arriva
        self.p_accept = 0.85               # la destinataria accetta (PTT SI)
        self.p_dl = 0.95                   # lo scaricamento dal nodo riesce
        self.b_under_nb = lambda rng, h: poisson(rng, 2.0 / 3600.0, 0, h)           # istanti in cui NB sente B (transiti, trasmissioni)
        self.b_under_na = lambda rng, h: []                                         # istanti in cui NA sente B (B transita nella zona di NA)
        self.a_under_na = lambda rng, h: poisson(rng, 3.0 / 3600.0, 0, h)           # istanti in cui NA sente A (serve a dirgli «consegnato»)
        self.__dict__.update(kw)


def poisson(rng, rate_per_s, t0, t1):
    out, t = [], t0
    while rate_per_s > 0:
        t += rng.expovariate(rate_per_s)
        if t >= t1:
            break
        out.append(t)
    return out


def run_one(cfg, seed, horizon_s=EXPIRY_S):
    """Un oggetto creato a t=0 (la mobile A l'ha gia' depositato in NA, o ci riprova). Ritorna un dizionario con gli istanti e il numero di tentativi."""
    rng = random.Random(seed)
    res = dict(delivered=None, confirmed=None, attempts=0, forwarded=None, via=None, expired=False)
    heard_nb = sorted(cfg.b_under_nb(rng, horizon_s))                # istanti in cui NB sente B
    heard_na = sorted(cfg.b_under_na(rng, horizon_s))                # istanti in cui NA sente B
    heard_a = sorted(cfg.a_under_na(rng, horizon_s))                 # istanti in cui NA sente A
    # il deposito in NA: se fallisce A ritenta subito, ogni 30 s (modello: qualche tentativo)
    t0 = 0.0
    while rng.random() >= cfg.p_up:
        t0 += 30.0
    ev = []                                                          # (tempo, ordine, tipo)
    n = 0
    def push(t, kind):
        nonlocal n
        n += 1
        heapq.heappush(ev, (t, n, kind))
    # tentativi a scalare (NA -> NB)
    gaps = attempt_gaps(cfg.scale)
    t = t0
    push(t, "attempt")
    nxt = t
    # eventi che innescano un tentativo subito
    if cfg.event_triggers:
        for h in heard_nb:
            push(h, "heard_b_nb")
        for h in heard_na:
            push(h, "heard_b_na")
        # ritorno di Internet: campionato a minuti (ogni 5 min si guarda lo stato)
        prev = cfg.net(0.0)
        tt = 300.0
        while tt < horizon_s:
            cur = cfg.net(tt)
            if cur and not prev:
                push(tt, "net_back")
            prev = cur
            tt += 300.0
    else:
        for h in heard_nb:
            push(h, "heard_b_nb_passive")                            # NB sente B ma NA non lo sa: serve solo per la consegna da NB
        for h in heard_na:
            push(h, "heard_b_na_passive")
    for h in heard_a:
        push(h, "heard_a")
    at_nb = False                                                    # l'oggetto e' arrivato in NB
    last_ask = -1e9
    delivered_at = None
    pending_attempt = True
    last_heard_nb_t = -1e9
    cur_gap = [FIRST_GAP_S]                                          # l'intervallo dei tentativi a calendario in questo momento
    last_attempt = [-1e9]
    def schedule_next(now):
        g = next(gaps)
        cur_gap[0] = g
        push(now + g, "attempt")
    def trigger_ok(now, kind):
        """Un tentativo innescato da un evento non deve diventare ad oltranza: il ritorno di Internet vale sempre (e' raro); gli altri eventi solo se dall'ultimo tentativo e' passata almeno
        la meta' dell'intervallo a calendario di adesso (mai meno di 10 minuti): i transiti frequenti del destinatario non fanno tentativi a raffica."""
        if kind == "net_back":
            return now - last_attempt[0] >= 60.0
        return now - last_attempt[0] >= max(FIRST_GAP_S, cur_gap[0] / 2)
    def try_forward(now):
        res["attempts"] += 1
        ok_net = cfg.net(now) and rng.random() < cfg.p_net and (now - last_heard_nb_t <= REFLECTOR_MEMORY_S or True)
        if cfg.net(now) and rng.random() < cfg.p_net:
            return "rete"
        if rng.random() < cfg.p_24:
            return "2,4 GHz"
        if rng.random() < cfg.p_radio:
            return "radio"
        return None
    def ask_b(now):
        """NB chiede a B (se la sente) di scaricare; ritorna True se B ha scaricato."""
        nonlocal last_ask
        if now - last_ask < ASK_AGAIN_S:
            return False
        last_ask = now
        if rng.random() < cfg.p_req and rng.random() < cfg.p_accept and rng.random() < cfg.p_dl:
            return True
        return False
    while ev:
        t, _, kind = heapq.heappop(ev)
        if t > t0 + EXPIRY_S:
            res["expired"] = delivered_at is None
            break
        if delivered_at is not None and res["confirmed"] is not None:
            break
        if kind in ("attempt", "net_back", "heard_b_nb", "heard_b_na") and not at_nb and delivered_at is None:
            if kind == "heard_b_na":
                # B e' sotto NA: NA gliela consegna da se' (richiesta in voce e scaricamento)
                if ask_b(t):
                    delivered_at = t; res["delivered"] = t; res["via"] = "diretta da NA"
                continue
            if kind == "heard_b_nb":
                last_heard_nb_t = t
            if kind != "attempt" and not trigger_ok(t, kind):
                continue
            last_attempt[0] = t
            via = try_forward(t)
            if kind == "attempt":
                schedule_next(t)
            if via:
                at_nb = True; res["forwarded"] = t; res["via"] = via
                last_ask = -1e9
                # NB consegna alla prossima volta che sente B (o subito se lo sente adesso: istante piu' vicino)
                for h in heard_nb:
                    if h >= t:
                        push(h, "nb_heard_b")
                        break
                # se NB aveva sentito B da meno di 10 minuti, la consegna e' subito
                if t - last_heard_nb_t <= REFLECTOR_MEMORY_S:
                    push(t, "nb_heard_b")
        elif kind in ("heard_b_nb", "heard_b_nb_passive", "nb_heard_b") and at_nb and delivered_at is None:
            last_heard_nb_t = t if kind != "nb_heard_b" else last_heard_nb_t
            if ask_b(t):
                delivered_at = t; res["delivered"] = t
            else:
                # B non ha scaricato: alla prossima volta che NB lo sente (almeno 10 minuti dopo) si richiede
                for h in heard_nb:
                    if h >= t + ASK_AGAIN_S:
                        push(h, "nb_heard_b")
                        break
        elif kind == "attempt" and delivered_at is not None:
            pass
        elif kind in ("heard_b_nb_passive", "heard_b_na_passive") and delivered_at is None and not at_nb:
            if kind == "heard_b_na_passive" and ask_b(t):
                delivered_at = t; res["delivered"] = t; res["via"] = "diretta da NA"
        elif kind == "heard_a" and delivered_at is not None and res["confirmed"] is None:
            if t >= delivered_at:
                res["confirmed"] = t                                 # alla prima volta che NA sente A dopo la consegna: «consegnato a IK5PWR»
    if delivered_at is None:
        res["expired"] = True
    return res


def summarize(cfg, n=300, seed0=1000):
    rs = [run_one(cfg, seed0 + i) for i in range(n)]
    lat = [r["delivered"] for r in rs if r["delivered"] is not None]
    conf = [r["confirmed"] - r["delivered"] for r in rs if r["confirmed"] is not None and r["delivered"] is not None]
    return dict(n=n, delivered=len(lat) / n, median=statistics.median(lat) if lat else None, p90=sorted(lat)[int(0.9 * len(lat)) - 1] if len(lat) >= 10 else None,
                attempts=sum(r["attempts"] for r in rs) / n, confirmed=sum(1 for r in rs if r["confirmed"] is not None) / n,
                conf_delay=statistics.median(conf) if conf else None, vias={v: sum(1 for r in rs if r["via"] == v) for v in set(r["via"] for r in rs if r["via"])})


def fmt_t(s):
    if s is None:
        return "-"
    if s < 90:
        return "%.0f s" % s
    if s < 5400:
        return "%.0f min" % (s / 60)
    if s < 2 * DAY:
        return "%.1f h" % (s / 3600)
    return "%.1f giorni" % (s / DAY)


def main():
    print("Percorso completo di un oggetto (300 oggetti per scenario, 7 giorni di scadenza). Tentativi a scalare: 6 ogni 10 min, poi 20, 40, 80, 160, 320, 640 min, poi uno ogni 24 h.")
    ts = attempt_times(EXPIRY_S)
    print("Tentativi in 7 giorni con il link sempre rotto: a scalare %d, ogni 10 minuti %d.\n" % (len(ts), len(attempt_times(EXPIRY_S, scale=False))))
    print("%-62s %9s %10s %10s %9s %9s" % ("scenario", "consegna", "mediana", "90%", "tentativi", "conferma"))
    def row(name, cfg):
        s = summarize(cfg)
        print("%-62s %8.0f%% %10s %10s %9.1f %8.0f%%" % (name, 100 * s["delivered"], fmt_t(s["median"]), fmt_t(s["p90"]), s["attempts"], 100 * s["confirmed"]))
        return s
    row("1) Internet su, B attiva sotto NB (2 transiti/ora)", Config())
    row("2) Internet giu', radio fra i nodi p=0,5, B attiva sotto NB", Config(net=lambda t: False, p_radio=0.5))
    row("3) Internet giu', radio p=0,5 e 2,4 GHz p=0,9 (ottima copertura)", Config(net=lambda t: False, p_radio=0.5, p_24=0.9))
    row("4) Internet giu', nodi fuori portata, B solo sotto NB", Config(net=lambda t: False))
    row("5) come 4, e B passa sotto NA dopo 2 giorni", Config(net=lambda t: False, b_under_na=lambda rng, h: [2 * DAY + rng.uniform(0, 600)]))
    row("6) Internet giu' per 6 ore, poi torna", Config(net=lambda t: t >= 6 * 3600))
    row("7) Internet giu' per 3 giorni, poi torna", Config(net=lambda t: t >= 3 * DAY))
    row("8) B fuori rete per 1 giorno, poi attiva sotto NB", Config(b_under_nb=lambda rng, h: poisson(rng, 2.0 / 3600.0, DAY, h)))
    row("9) B molto rara (un transito ogni 6 ore) sotto NB", Config(b_under_nb=lambda rng, h: poisson(rng, 1.0 / (6 * 3600.0), 0, h)))
    print("\nConfronto fra tentativi a scalare e ogni 10 minuti, con Internet giu' per 3 giorni (7 giorni di scadenza):")
    for name, kw in (("a scalare, con tentativo subito al ritorno di Internet", dict(scale=True, event_triggers=True)), ("a scalare, SENZA tentativo al ritorno", dict(scale=True, event_triggers=False)),
                     ("ogni 10 minuti, SENZA tentativo al ritorno", dict(scale=False, event_triggers=False))):
        s = summarize(Config(net=lambda t: t >= 3 * DAY, **kw))
        print("  %-52s consegna %3.0f%%, mediana %9s, tentativi %6.1f per oggetto" % (name, 100 * s["delivered"], fmt_t(s["median"]), s["attempts"]))


if __name__ == "__main__":
    main()
