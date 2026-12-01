#!/usr/bin/env python3
"""Ora dai BEACON (decisione del 02/12/2026): riferimento Python della regola di adozione e di propagazione dell'ora, uguale a firmware/v3/src/clock.h + beacon_time.h.
Un orologio ha: ora UTC (ms), sorgente, incertezza dichiarata, istante di impostazione e salti dalla sorgente. L'incertezza cresce con la deriva (20 ppm); vince l'incertezza minore.
Un BEACON porta l'UTC dell'inizio della trasmissione, l'incertezza e i salti; chi lo sente aggiunge la durata del frame in aria e un termine per salto."""
import math

DRIFT_PPM = 20
HOP_MS = 10                 # incertezza aggiunta a ogni salto: istante di partenza e di rilevamento del frame (da misurare su schede)
MAX_HOPS = 4                # oltre, l'ora non si propaga (l'incertezza sarebbe troppo grande)
MAX_SIGMA_TX_MS = 1000      # una stazione con incertezza maggiore non mette l'ora nel BEACON
SRC_NONE, SRC_PHONE, SRC_PHONE_GPS, SRC_BOARD_GPS, SRC_BEACON = 0, 1, 2, 3, 4


class Clock:
    def __init__(self):
        self.valid = False
        self.utc = 0
        self.src = SRC_NONE
        self.sigma0 = 0
        self.set_at = 0
        self.hops = 0

    def sigma_now(self, now_ms):
        drift = math.ceil((now_ms - self.set_at) * DRIFT_PPM / 1e6)
        return self.sigma0 + drift

    def set(self, utc_ms, src, sigma_ms, now_ms, hops=0):
        """True se adottata: incertezza minore o uguale a quella di ora (a parita' vince la piu' recente)."""
        if src == SRC_NONE or sigma_ms == 0:
            return False
        sigma_ms = min(sigma_ms, 600000)
        if self.valid and sigma_ms > self.sigma_now(now_ms):
            return False
        self.utc, self.src, self.sigma0, self.set_at, self.valid, self.hops = utc_ms, src, sigma_ms, now_ms, True, hops
        return True

    def utc_ms(self, now_ms):
        return self.utc + (now_ms - self.set_at) if self.valid else 0


def beacon_time(clk, now_ms):
    """(utc_ms, sigma_ms, hops) da mettere in un BEACON che parte ora, o None se non c'e' un'ora abbastanza buona."""
    if not clk.valid:
        return None
    s = clk.sigma_now(now_ms)
    if s > MAX_SIGMA_TX_MS or clk.hops > MAX_HOPS:
        return None
    return clk.utc_ms(now_ms), max(1, s), clk.hops


def on_beacon(clk, d, airtime_ms, now_ms):
    """d = BEACON decodificato (con utc_ms, sigma_ms, hops); `now_ms` = fine ricezione sull'orologio locale. Ritorna True se l'ora e' stata adottata."""
    if "utc_ms" not in d or d["hops"] + 1 > MAX_HOPS:
        return False
    utc_at_end = d["utc_ms"] + int(math.ceil(airtime_ms))
    return clk.set(utc_at_end, SRC_BEACON, d["sigma_ms"] + HOP_MS, now_ms, d["hops"] + 1)
