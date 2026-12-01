#!/usr/bin/env python3
"""Grafo di ascolto del GRUPPO (1/12/2026): chi sente chi, e la decisione che ne ricava il mittente (modalita', gradino, gruppi del ping-pong, riserva).
Decisioni dell'autore: giro di ascolto a slot dopo il GRUPPO provvisorio (BEACON nel proprio slot, ognuno riporta con una GRAFO); due ripetitori 'si coprono' se l'incrocio supera il margine
del mittente meno 6 dB di cattura; il cambio durante l'invio e' deciso dalle HAVE (vedi tools/sim_ripetitori.py).
Le soglie: 6 dB di margine per i ripetitori di una catena (decisione del 30/11/2026), almeno 3 ripetitori per il ping-pong, almeno 2 per un gruppo.
STUDIO sul PC, nessuna misura. Provato in tests/sim/test_grafo_ascolto.py."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import frame_mesh as fm  # noqa: E402
import protocollo_immagini as pi  # noqa: E402
from sim_immagini import noise_floor_dbm  # noqa: E402

LISTEN_RUNG = 10                       # il giro di ascolto si fa a R10 (gradino di incontro)

CAPTURE_DB = 6.0
CHAIN_MARGIN_DB = 6.0
CQ_MARGIN_DB = 3.0
MIN_GROUP, MIN_PINGPONG = 2, 3


class Graph:
    """snr[(ascoltatore, trasmettitore)] in dB: l'SNR con cui l'ascoltatore ha sentito il BEACON del trasmettitore a R10. Le stazioni sono i ripetitori 0..m-1, SENDER e DEST.
    Si usa l'SNR e non l'RSSI perche' l'RSSI a 8 bit si ferma a -128 dBm mentre a R10 si sente fino a -137 dBm e oltre (SNR fino a -20 dB): l'RSSI assoluto si ricava
    dall'SNR con il rumore di fondo del gradino di ascolto."""
    SENDER, DEST = fm.GRAFO_SENDER, fm.GRAFO_DEST

    def __init__(self, m):
        self.m = m
        self.snr = {}

    def set(self, listener, talker, snr):
        self.snr[(listener, talker)] = snr

    def set_margin(self, listener, talker, margin, rung):
        """Comodo per i simulatori: fissa il collegamento da un margine in dB al gradino `rung`."""
        self.snr[(listener, talker)] = pi.sensitivity_dbm(rung) + margin - noise_floor_dbm(LISTEN_RUNG)

    def get(self, listener, talker):
        return self.snr.get((listener, talker))

    @classmethod
    def from_frames(cls, m, frames):
        """Costruisce il grafo dalle GRAFO dei ripetitori e del destinatario. frames = {posizione dell'ascoltatore: bytes}. Una voce assente = BEACON non decodificato."""
        g = cls(m)
        for listener, fr in frames.items():
            d = fm.decode(fr)
            assert d and d["nome"] == "GRAFO", "frame non GRAFO"
            for pos, _rssi, snr in d["entries"]:
                g.set(listener, pos, snr)
        return g

    def to_frame(self, listener, obj, rev=0):
        entries = []
        for (l, t) in sorted(self.snr):
            if l != listener:
                continue
            snr = self.snr[(l, t)]
            rssi = max(-128, min(127, round(snr + noise_floor_dbm(LISTEN_RUNG))))        # RSSI a 8 bit (si ferma a -128 dBm): informativo, il grafo usa l'SNR
            entries.append((t, rssi, max(-128, min(127, round(snr)))))
        return fm.enc_grafo(obj, rev, entries)


def margin(g, a, b, rung):
    """Margine in dB con cui `a` sente `b` al gradino `rung` (None se non lo sente): SNR + rumore di fondo a R10 = RSSI, meno la sensibilita' del gradino."""
    s = g.get(a, b)
    return None if s is None else s + noise_floor_dbm(LISTEN_RUNG) - pi.sensitivity_dbm(rung)


def _mg(g, a, b, rung):
    """Margine, o -99 dB se `a` non sente `b` (un margine di esattamente 0 dB e' un margine: non si confonde con 'non sentito')."""
    v = margin(g, a, b, rung)
    return -99.0 if v is None else v


def covers(g, relay_tx, relay_rx):
    """Il ripetitore `relay_tx` che trasmette a D copre il frame del mittente a `relay_rx`: si sente almeno quanto il mittente meno CAPTURE_DB (stesso rumore: basta l'SNR)."""
    x, s = g.get(relay_rx, relay_tx), g.get(relay_rx, Graph.SENDER)
    return x is not None and s is not None and x > s - CAPTURE_DB


def decidi(g, rungs, chain_margin=CHAIN_MARGIN_DB, cq=False):
    """Dal grafo ricava: gradino (il piu' veloce fra `rungs` a cui almeno MIN_GROUP ripetitori hanno `chain_margin` dB verso il mittente E verso il destinatario), ripetitori AMMESSI e
    RISERVA, coppie che si coprono, modalita' e gruppo (0/1) di ogni ammesso. Ritorna un dizionario."""
    m = g.m
    th = CQ_MARGIN_DB if cq else chain_margin
    chosen = None
    for r in sorted(rungs, key=lambda x: pi.net_rate_bps(x), reverse=True):
        adm = [j for j in range(m) if _mg(g, j, Graph.SENDER, r) >= th and _mg(g, Graph.DEST, j, r) >= th]
        if len(adm) >= MIN_GROUP:
            chosen = (r, adm)
            break
    if chosen is None:
        return dict(mode=fm.MODE_TWO_PHASE, rung=None, admit=[], reserve=[], groups={}, covered=[], reason="nessun gradino con almeno 2 ripetitori")
    r, adm = chosen
    reserve = [j for j in range(m) if j not in adm and _mg(g, j, Graph.SENDER, r) >= CQ_MARGIN_DB and _mg(g, Graph.DEST, j, r) >= CQ_MARGIN_DB]
    covered = sorted((a, b) for a in adm for b in adm if a != b and covers(g, a, b))
    out = dict(rung=r, admit=adm, reserve=reserve, covered=covered)
    if len(adm) < MIN_PINGPONG:
        out.update(mode=fm.MODE_TWO_PHASE, groups={j: j % 2 for j in adm}, reason="meno di %d ripetitori ammessi" % MIN_PINGPONG)
        return out
    # i ripetitori che si coprono devono stare nello stesso gruppo (il gruppo che ascolta non e' coperto da quello che trasmette): componenti del grafo di copertura
    comp, seen = [], set()
    for j in adm:
        if j in seen:
            continue
        stack, c = [j], set()
        while stack:
            x = stack.pop()
            if x in c:
                continue
            c.add(x)
            stack += [y for (a, b) in covered for (u, y) in ((a, b), (b, a)) if u == x and y not in c]
        seen |= c
        comp.append(sorted(c))
    if len(comp) < 2:
        out.update(mode=fm.MODE_TWO_PHASE, groups={j: j % 2 for j in adm}, reason="i ripetitori si coprono tutti: niente sovrapposizione")
        return out
    comp.sort(key=len, reverse=True)
    groups, size = {}, [0, 0]
    for c in comp:                         # componenti dalla piu' grande: ogni gruppo prende la successiva (il piu' bilanciato)
        k = 0 if size[0] <= size[1] else 1
        for j in c:
            groups[j] = k
        size[k] += len(c)
    out.update(mode=fm.MODE_PINGPONG, groups=groups, reason="gruppi senza coperture fra loro (%d e %d ripetitori)" % tuple(size))
    return out


def costo_ascolto(m, rung=10):
    """Secondi del giro di ascolto a R10: m BEACON (7 byte) + m GRAFO + la GRAFO del destinatario, con la guardia di commutazione fra gli slot (0,15 s)."""
    g = pi.frame_airtime_s(rung, 7) + 0.15
    gr = pi.frame_airtime_s(rung, 2 + 4 + 3 * (m + 1)) + 0.15
    return (m + 1) * g + (m + 1) * gr          # i BEACON di ripetitori e mittente; le GRAFO dei ripetitori e del destinatario
