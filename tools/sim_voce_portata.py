#!/usr/bin/env python3
"""Voce diretta fra due mobili: quanta portata si guadagna cambiando modo (03/12/2026). STUDIO: modello di canale del progetto (sigmoide sul margine, affievolimento 1,5 dB,
esponente della lunghezza del pacchetto) piu' una perdita di percorso a esponente n e ombra log-normale: nessuna misura su schede.
Un modo = codec (3200, 1200, 700C, 450) + gradino + durata della voce in un pacchetto (intestazione di 12 byte come la V2). La voce in tempo reale non ha ritrasmissione:
un pacchetto perso e' un buco della durata del pacchetto, quindi il criterio e' la perdita di pacchetti. Uso: python3 tools/sim_voce_portata.py"""
import math
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import protocollo_immagini as pi  # noqa: E402
from sim_ripetitori import p_ok  # noqa: E402

PT_DBM = 17.0                 # potenza normale della scheda; antenne a 0 dBi
FREQ_MHZ = 433.475
FADE_DB = 1.5                 # affievolimento veloce, per pacchetto
SHADOW_DB = 6.0               # ombra lenta per collegamento (log-normale)
HDR = 12                      # intestazione del pacchetto di voce (come la V2)
EXTRA_LOSS_DB = 0.0           # perdita fissa di calibrazione (corpo, antenna corta, suolo): vedi --ref-km
FSPL_1M = 20 * math.log10(4 * math.pi * 1.0 / (299.792458 / FREQ_MHZ))     # perdita a 1 m (spazio libero)

# nome, bit/s del codec, gradino, secondi di voce per pacchetto
MODI = [
    ("3200 a R5 (V2 Standard)", 3200, 5, 0.48),
    ("3200 a R6", 3200, 6, 0.48),
    ("1200 a R7", 1200, 7, 0.48),
    ("1200 a R8", 1200, 8, 1.0),
    ("700C a R8", 700, 8, 0.48),
    ("700C a R8, pacchetti da 1 s", 700, 8, 1.0),
    ("450 a R9, pacchetti da 1 s", 450, 9, 1.0),
    ("450 a R9, pacchetti da 2 s", 450, 9, 2.0),
]
BASE = MODI[0]


def pkt_bytes(bps, secs):
    return int(bps * secs / 8) + HDR


def occupancy(modo):
    nome, bps, r, secs = modo
    return pi.frame_airtime_s(r, pkt_bytes(bps, secs)) / secs


def latency_s(modo):
    nome, bps, r, secs = modo
    return secs + pi.frame_airtime_s(r, pkt_bytes(bps, secs))


def path_loss(d, n):
    return FSPL_1M + 10 * n * math.log10(max(d, 1.0))


def per_at_margin(margin_db, nbytes, rng=None, samples=400):
    """Perdita media di pacchetti con un margine medio dato, sull'affievolimento veloce."""
    r = rng or random.Random(1)
    ok = 0.0
    for _ in range(samples):
        ok += p_ok(margin_db + r.gauss(0, FADE_DB), nbytes)
    return 1.0 - ok / samples


def margin_at(d, modo, n, shadow=0.0):
    nome, bps, r, secs = modo
    return PT_DBM - EXTRA_LOSS_DB - path_loss(d, n) - shadow - pi.sensitivity_dbm(r)


def range_for_per(modo, n, per_target, shadow=0.0):
    """Distanza (m) alla quale la perdita media raggiunge per_target (bisezione): oltre, la voce ha troppi buchi."""
    nome, bps, r, secs = modo
    nb = pkt_bytes(bps, secs)
    lo, hi = 1.0, 2e6
    for _ in range(60):
        mid = math.sqrt(lo * hi)
        if per_at_margin(margin_at(mid, modo, n, shadow), nb) > per_target:
            hi = mid
        else:
            lo = mid
    return lo


def coverage(d, modo, n, per_target, trials=400, seed=3):
    """Frazione dei collegamenti (ombra log-normale) a distanza d con perdita di pacchetti entro il limite."""
    nome, bps, r, secs = modo
    nb = pkt_bytes(bps, secs)
    rng = random.Random(seed)
    good = 0
    for _ in range(trials):
        sh = rng.gauss(0, SHADOW_DB)
        if per_at_margin(margin_at(d, modo, n, sh), nb, rng, 60) <= per_target:
            good += 1
    return good / trials


def calibrate(ref_km, n=2.7):
    """Imposta la perdita fissa in modo che la portata della V2 (3200 a R5, perdita 10 %) a esponente n sia ref_km. E' una ASSUNZIONE, non una misura: serve a dare una scala ai metri."""
    global EXTRA_LOSS_DB
    EXTRA_LOSS_DB = 0.0
    d = range_for_per(BASE, n, 0.10)
    EXTRA_LOSS_DB = 10 * n * math.log10(d / (ref_km * 1000.0))


def main(ref_km=None):
    if ref_km:
        calibrate(ref_km)
    print("Voce diretta fra due mobili: portata dei modi. +%g dBm, antenne 0 dBi, %g MHz, ombra %g dB, perdita fissa di calibrazione %.1f dB." % (PT_DBM, FREQ_MHZ, SHADOW_DB, EXTRA_LOSS_DB))
    print("Modello di canale del progetto con esponente di perdita n = 2,0 (visibilita'), 2,7 (periferia), 3,5 (urbano). Le distanze assolute valgono solo con la calibrazione;")
    print("i RAPPORTI rispetto alla V2 (3200 a R5) no. Perdita di pacchetti 10 % = voce buona.\n")
    print("%-30s %6s %7s %9s %6s | guadagno di portata sulla V2 per n = 2,0 / 2,7 / 3,5" % ("modo", "occup.", "latenza", "sens.", "pacch."))
    base = {n: range_for_per(BASE, n, 0.10) for n in (2.0, 2.7, 3.5)}
    for m in MODI:
        occ, lat = occupancy(m), latency_s(m)
        rr = {n: range_for_per(m, n, 0.10) for n in (2.0, 2.7, 3.5)}
        usable = "" if occ <= 0.9 else "  (OCCUPAZIONE OLTRE IL 90 %: non sostenibile)"
        extra = ("   [n=2,7: %.1f km]" % (rr[2.7] / 1000.0)) if ref_km else ""
        print("%-30s %5.0f%% %6.2fs %6.1f dBm %5d B | %s%s%s" % (m[0], 100 * occ, lat, pi.sensitivity_dbm(m[2]), pkt_bytes(m[1], m[3]),
              "  ".join("x%-5.2f" % (rr[n] / base[n]) for n in (2.0, 2.7, 3.5)), extra, usable))
    print("\nCopertura dei luoghi (ombra %g dB), n = 2,7, perdita di pacchetti entro il 20 %%, a distanza = multipli della portata V2" % SHADOW_DB)
    d0 = base[2.7]
    fs = (0.5, 1.0, 1.5, 2.0, 2.5, 3.0)
    print("%-30s" % "distanza / portata V2" + "".join("%8.1fx" % f for f in fs))
    for m in MODI:
        print("%-30s" % m[0] + "".join("%8.0f%%" % (100 * coverage(d0 * f, m, 2.7, 0.20)) for f in fs))
    print("\nNon simulato: qualita' del parlato dei modi lenti, interferenza con le V2, movimento, altezza delle antenne, ritardo di commutazione fra i turni.")


if __name__ == "__main__":
    ref = None
    if "--ref-km" in sys.argv:
        ref = float(sys.argv[sys.argv.index("--ref-km") + 1])
    main(ref)
