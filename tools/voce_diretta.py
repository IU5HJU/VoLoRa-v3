#!/usr/bin/env python3
"""Voce diretta fra due mobili V3 (decisioni del 03/12/2026, docs/voce-diretta-portata.md): riferimento Python del formato (frame VOCE 14/13), della scelta del modo, della
negoziazione iniziale (tempi, fasi per lo schermo) e di una conversazione a over. STUDIO: nessuna misura su schede.
Scala dei modi: 0 = 3200 a R5 (la V2), 1 = 1200 a R7, 2 = 700C a R8; pacchetti da 0,48 s. Il rapporto (RSSI, SNR, perdita %, modo proposto, pacchetti sentiti) viaggia nel primo pacchetto
di ogni over e dice cosa l'altra mobile ha sentito dell'over precedente; ciascuna mobile usa il modo che l'altra le ha proposto."""
import math
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import frame_mesh as fm  # noqa: E402
from img_frames import PROBE_BYTES  # noqa: E402
import protocollo_immagini as pi  # noqa: E402
from sim_ripetitori import p_ok  # noqa: E402

PACKET_S = 0.48
MARGIN_DB = 6.0            # margine per stare in un modo (come le immagini)
MARGIN_MIN_DB = 3.0        # sotto, neppure il modo piu' robusto regge
LOSS_DOWN = 20.0           # perdita % che fa scendere di modo
LOSS_UP = 2.0              # perdita % sotto la quale si puo' salire
UP_OVERS = 2               # over buoni di fila prima di salire
HELLO_TIMEOUT_S = 25.0     # tempo massimo della chiamata senza risposta
HELLO_EVERY_S = 5.0

# id, nome, bit/s, gradino, byte di audio in un frame. I modi 0-2 hanno un frame ogni 0,48 s; i modi 3-4 (G.711 a 64 kbit/s, 8 byte per millisecondo) un frame da 224 byte (28 ms)
# ogni 28 ms, perche' 0,48 s di G.711 sono 3840 byte e un frame LoRa/FSK ne porta al massimo 255. Estensione del 03/12/2026 (decisioni dell'autore: piu' qualita', G.711, 2,4 GHz spento).
MODI = [
    (0, "3200 a R5", 3200, 5, 192),        # modo S: la V2 Standard
    (1, "1200 a R7", 1200, 7, 72),
    (2, "700C a R8", 700, 8, 42),
    (3, "G.711 a R1", 64000, 1, 224),      # alta qualita': FSK 100 kbit/s
    (4, "G.711 a R0", 64000, 0, 224),      # alta qualita': FSK 150 kbit/s
]
PERIODO_S = {0: PACKET_S, 1: PACKET_S, 2: PACKET_S, 3: 0.028, 4: 0.028}   # intervallo fra due frame (durata dell'audio che portano)
ROBUSTO = 2
# Profili del menu "Voce diretta": ordine dei modi dal migliore al piu' robusto
PROFILI = {
    "S": [0],                              # Diretta standard: la V2 tal quale (3200 a R5), nessuna negoziazione
    "ALTE": [0, 1, 2],                    # alte prestazioni: come la decisione del 03/12/2026
    "ALTA": [4, 3, 0, 1, 2],               # alta qualita': G.711 se il margine lo permette, altrimenti si scende ai modi Codec2
}
LADDER = PROFILI["ALTA"]
# 2,4 GHz (Ebyte E28 dietro una seriale): nella scala ma SPENTO fino alle misure (latenza, buffer, capacita' non note): nessun numero inventato
MODO_24GHZ_ATTIVO = False


def pack_700c(frames):
    """12 frame Codec2 700C (ognuno 4 byte, di cui contano i 28 bit alti: l'uscita del codec e' riempita a zero) in 42 byte: 12 x 28 bit = 336 bit."""
    if len(frames) != 12 or any(len(f) != 4 for f in frames):
        raise ValueError("12 frame da 4 byte")
    v = 0
    for f in frames:
        v = (v << 28) | (int.from_bytes(f, "big") >> 4)
    return v.to_bytes(42, "big")


def unpack_700c(b):
    if len(b) != 42:
        raise ValueError("42 byte")
    v = int.from_bytes(b, "big")
    return [(((v >> (28 * (11 - i))) & 0xFFFFFFF) << 4).to_bytes(4, "big") for i in range(12)]


def frame_len(mode, start=False):
    """Byte del frame VOCE: tipo e sottotipo (2), flag e sequenza (2), 18 con START, poi l'audio."""
    return 4 + (18 if start else 0) + MODI[mode][4]


def airtime_s(mode, start=False):
    return pi.frame_airtime_s(MODI[mode][3], frame_len(mode, start))


def occupancy(mode):
    return airtime_s(mode) / PERIODO_S[mode]


def sens(mode):
    return pi.sensitivity_dbm(MODI[mode][3])


def best_mode(level_dbm, profilo="ALTA"):
    """Il modo di qualita' migliore del profilo che regge con MARGIN_DB; altrimenti il piu' robusto se c'e' MARGIN_MIN_DB; altrimenti None (nessun collegamento).
    Profilo "S": solo il modo 0, ma senza negoziazione ne' soglie: e' la V2."""
    lad = PROFILI[profilo]
    if profilo == "S":
        return 0
    for m in lad:
        if level_dbm - sens(m) >= MARGIN_DB:
            return m
    return lad[-1] if level_dbm - sens(lad[-1]) >= MARGIN_MIN_DB else None


def group_mode(levels_dbm, profilo="ALTA"):
    """Due o piu' stazioni sulla stessa frequenza: un solo modo per tutte (si trasmette una volta sola, tutti ascoltano). Decide la piu' debole: il modo e' quello che regge al livello minimo."""
    return best_mode(min(levels_dbm), profilo) if levels_dbm else None


def _giu(m, lad):
    i = lad.index(m)
    return lad[min(i + 1, len(lad) - 1)]


def _su(m, lad):
    i = lad.index(m)
    return lad[max(i - 1, 0)]


def propose(current, level_dbm, loss_pct, good_overs, profilo="ALTA"):
    """Il modo che il ricevitore propone al mittente per il prossimo over: scende di un modo se la perdita supera LOSS_DOWN, sale di un modo dopo UP_OVERS over buoni se il margine al modo
    piu' veloce regge; altrimenti resta. Ritorna (modo proposto, over buoni consecutivi aggiornati)."""
    lad = PROFILI[profilo]
    if current not in lad:
        current = lad[-1]
    if loss_pct > LOSS_DOWN:
        return _giu(current, lad), 0
    if loss_pct < LOSS_UP:
        good_overs += 1
        if good_overs >= UP_OVERS and current != lad[0] and level_dbm - sens(_su(current, lad)) >= MARGIN_DB:
            return _su(current, lad), 0
        return current, good_overs
    return current, 0


# ---------------------------------------------------------------------------------------------------------- negoziazione iniziale
PROBES = 3                 # raffica di PROBE della negoziazione (decisione del 03/12/2026): circa 13 s a R10


def negotiation_timeline(margin_r10_db, seed=1, fade_db=1.5, probes=PROBES):
    """Fasi e tempi (secondi) della negoziazione a R10 con una mobile che risponde a un nominativo: HELLO con ritentativi ogni 5 s (massimo 25 s), risposta, PROBE, MODE-SET, ACK.
    `margin_r10_db` e' il margine del collegamento a R10. Con probes=3 (di base, scelta del 03/12/2026) si manda una raffica di 3 PROBE e si usa il loro rapporto; con probes=0 la misura e' quella che la risposta all'HELLO porta gia' (RSSI e SNR, come nelle immagini: niente raffica);
    con probes=8 e' la raffica delle immagini. Ritorna dict(ok, motivo, eventi=[(t, fase, dettaglio)], totale). Fasi: CERCO, TROVATO, MISURO, SCELGO, COLLEGATI."""
    rng = random.Random(seed)
    air = lambda n: pi.frame_airtime_s(10, n)
    guard = 0.15
    hello_b, reply_b, probe_b, rep_b, ms_b, ack_b = 40, 30, PROBE_BYTES, 12, 10, 8
    def hear(nbytes):
        return rng.random() < p_ok(margin_r10_db + rng.gauss(0, fade_db), nbytes)
    t, ev = 0.0, [(0.0, "CERCO", "")]
    next_try = 0.0
    found = False
    while t <= HELLO_TIMEOUT_S and not found:
        if t < next_try:
            t = next_try
            continue
        t += air(hello_b) + guard
        if hear(hello_b):
            t += guard + air(reply_b)
            if hear(reply_b):
                found = True
                ev.append((t, "TROVATO", "risposta all'HELLO"))
                break
        next_try += HELLO_EVERY_S
        t = max(t, next_try - HELLO_EVERY_S + air(hello_b))
    if not found:
        return dict(ok=False, motivo="nessuna risposta", eventi=ev, totale=min(t, HELLO_TIMEOUT_S))
    ev.append((t, "MISURO", "dal livello dell'HELLO" if probes == 0 else "0/%d" % probes))
    if probes:
        heard = 0
        for i in range(probes):
            t += air(probe_b) + guard
            heard += hear(probe_b)
            ev.append((t, "MISURO", "%d/%d" % (i + 1, probes)))
        t += guard + air(rep_b)
        if heard == 0 or not hear(rep_b):
            return dict(ok=False, motivo="misura persa", eventi=ev, totale=t)
    ev.append((t, "SCELGO", "modo dal livello"))
    for _ in range(3):
        t += air(ms_b) + guard
        if hear(ms_b):
            t += guard + air(ack_b)
            if hear(ack_b):
                ev.append((t, "COLLEGATI", ""))
                return dict(ok=True, motivo="", eventi=ev, totale=t)
    return dict(ok=False, motivo="cambio di modo non confermato", eventi=ev, totale=t)


# ---------------------------------------------------------------------------------------------------------- conversazione a over
def conversation(dist_m, n_overs=24, seed=1, adaptive=True, fixed_mode=0, path_n=2.7, shadow_db=0.0, extra_loss_db=20.7, profilo="ALTE"):
    """Due mobili a `dist_m` metri si alternano in over da 3-8 s. Ritorna un dizionario per over (chi parla, modo, perdita %, usabile). `extra_loss_db`: calibrazione di
    tools/sim_voce_portata.py (la V2 a 2 km con n = 2,7: e' un'assunzione). Con adaptive=False usa sempre fixed_mode (0 = la V2).
    Ciclo adattivo: chi ascolta un over calcola la proposta di modo per chi ha parlato (propose) e la mette nel proprio START dell'over successivo; se quel primo pacchetto
    viene sentito, chi ha parlato usa il modo proposto nel suo over seguente."""
    import sim_voce_portata as sv
    sv.EXTRA_LOSS_DB = extra_loss_db
    rng = random.Random(seed)
    prx_mean = sv.PT_DBM - sv.EXTRA_LOSS_DB - sv.path_loss(dist_m, path_n) - shadow_db
    if adaptive:
        m0 = best_mode(prx_mean, profilo)        # le PROBE a R10 danno lo stesso livello: si parte dal modo che regge con il margine
        start = m0 if m0 is not None else PROFILI[profilo][-1]
    else:
        start = fixed_mode
    mode = {0: start, 1: start}
    proposal_for = {0: start, 1: start}          # modo che l'altra mobile mi ha proposto (e mi e' arrivato)
    pending = {0: None, 1: None}                 # proposta che ho calcolato per l'altra e che porto nel mio prossimo START
    good = {0: 0, 1: 0}
    out = []
    for o in range(n_overs):
        s = o % 2
        l = 1 - s
        if adaptive:
            mode[s] = proposal_for[s]
        m = mode[s]
        npk = max(1, int(rng.uniform(3, 8) / PERIODO_S[m]))
        ok, levels = 0, []
        for i in range(npk):
            prx = prx_mean + rng.gauss(0, 1.5)
            if rng.random() < p_ok(prx - sens(m), frame_len(m, start=(i == 0))):
                ok += 1
                levels.append(prx)
                if i == 0 and adaptive and pending[s] is not None:
                    proposal_for[l] = pending[s]          # il primo pacchetto (START) porta la proposta dell'over precedente
                    pending[s] = None
        loss = 100.0 * (1 - ok / npk)
        out.append(dict(over=o, tx=s, mode=m, loss=loss, usable=loss <= LOSS_DOWN))
        if adaptive:
            if levels:
                pending[l], good[l] = propose(m, sum(levels) / len(levels), loss, good[l], profilo)
            else:
                pending[l], good[l] = _giu(m if m in PROFILI[profilo] else PROFILI[profilo][-1], PROFILI[profilo]), 0
    return out


def main():
    print("Voce diretta fra due mobili V3: frame VOCE, scelta del modo e negoziazione (tempi con la scala dei modi):")
    print("%-12s %8s %10s %10s %12s %12s" % ("modo", "frame", "in aria", "occup.", "sensibilita'", "livello 6dB"))
    for m in MODI:
        print("%-12s %6d B %8.3f s %8.0f %% %10.1f dBm %9.1f dBm" % (m[1], frame_len(m[0]), airtime_s(m[0]), 100 * occupancy(m[0]), sens(m[0]), sens(m[0]) + MARGIN_DB))
    print("2,4 GHz: nella scala ma spento fino alle misure (MODO_24GHZ_ATTIVO = %s)" % MODO_24GHZ_ATTIVO)
    print("\nNegoziazione a R10 (mediana di 30 prove; collegate / tempo mediano / minimo / massimo):")
    import statistics
    for probes, nome in ((0, "misura dell'HELLO, senza PROBE"), (3, "3 PROBE"), (8, "8 PROBE (come le immagini)")):
        for mg in (10.0, 3.0):
            res = [negotiation_timeline(mg, s, probes=probes) for s in range(1, 31)]
            okt = [r["totale"] for r in res if r["ok"]]
            print("  %-32s margine %4.1f dB: %2d/30, %.1f s (min %.1f, max %.1f)" % (nome, mg, len(okt), statistics.median(okt) if okt else 0, min(okt) if okt else 0, max(okt) if okt else 0))
    print("\nConversazione di 24 over, distanza in multipli della portata V2 (2 km a n = 2,7, assunzione): over usabili (perdita <= 20 %) con V2 fissa e con modo adattivo:")
    for f in (0.6, 1.0, 1.4, 1.8, 2.2):
        fx = ad = 0
        modes = []
        for s in range(1, 21):
            fx += sum(o["usable"] for o in conversation(2000 * f, 24, s, adaptive=False))
            c = conversation(2000 * f, 24, s, adaptive=True)
            ad += sum(o["usable"] for o in c)
            modes += [o["mode"] for o in c]
        print("  %.1fx: V2 fissa %3.0f %%   adattivo %3.0f %%   modo medio %.2f" % (f, 100 * fx / (24 * 20), 100 * ad / (24 * 20), sum(modes) / len(modes)))


if __name__ == "__main__":
    main()
