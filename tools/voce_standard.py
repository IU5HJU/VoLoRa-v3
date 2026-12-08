#!/usr/bin/env python3
"""Voce standard V3 (decisioni del 08/12/2026, docs/voce-standard-v3.md): riferimento Python. Codec2 3200 a R5 FISSO, nessuna negoziazione, turni a PTT, tutti in ascolto.
Il frame e' il VOCE 14/13 della voce diretta (tools/frame_mesh.py) con modo 0; in piu' il bit 5 del flag e' RELAYED (frame ritrasmesso da un ripetitore). La voce diretta V3 scarta
i frame con quel bit (bit riservato), la standard li accetta. Regole (esperienza della v2, protocollo.md): turno max 30 s, START (nominativo, posizione, rapporto) nel pacchetto 0 e
ogni 10 pacchetti, RELAYED mai ritrasmesso, deduplica per (nominativo, sequenza), fine turno dal flag o dopo 1,5 s di silenzio. STUDIO: nessuna misura su schede."""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import frame_mesh as fm  # noqa: E402
import voce_diretta as vd  # noqa: E402

MODE = 0                   # 3200 a R5, unico modo
PACKET_S = vd.PACKET_S     # 0,48 s di audio per pacchetto (12 frame Codec2 da 40 ms)
AUDIO_BYTES = vd.MODI[MODE][4]   # 192
START_EVERY = 10           # un pacchetto con START (nominativo e posizione) ogni 10, come la v2
TURN_MAX_S = 30.0          # turno massimo, come la v2
TURN_MAX_PACKETS = int(TURN_MAX_S / PACKET_S)   # 62
GAP_S = 1.5                # silenzio che chiude un turno senza flag di fine
RELAYED_BIT = 0x20         # bit 5 del flag
RELAY_SLOT_S = 0.020       # un ripetitore sceglie uno di RELAY_SLOTS intervalli da 20 ms dopo la fine del frame (CAD: chi sente l'altro in aria rinuncia)
RELAY_SLOTS = 6


def enc(seq, audio, call, pos, last=False, relayed=False, rssi=0, snr=0, loss_pct=0, heard=0):
    """Pacchetto della voce standard: START ogni START_EVERY pacchetti (e nel primo)."""
    if len(audio) != AUDIO_BYTES and not last:
        raise ValueError("audio di %d byte" % AUDIO_BYTES)
    start = seq % START_EVERY == 0
    b = bytearray(fm.enc_voce(MODE, seq, audio, start=start, last=last, call=call, pos=pos, rssi=rssi, snr=snr, loss_pct=loss_pct, proposed=0, heard=heard))
    if relayed:
        b[2] |= RELAYED_BIT
    return bytes(b)


def dec(b):
    """Decodifica; None se non e' un pacchetto della voce standard (altro modo, troncato, bit riservati)."""
    if len(b) < 4:
        return None
    relayed = bool(b[2] & RELAYED_BIT)
    c = bytearray(b)
    c[2] &= ~RELAYED_BIT & 0xFF
    d = fm.decode(bytes(c))
    if d is None or d["nome"] != "VOCE" or d["mode"] != MODE:
        return None
    d["relayed"] = relayed
    return d


def relay_copy(b):
    """La copia che un ripetitore ritrasmette (None se non va ripetuta: non e' voce standard o e' gia' RELAYED)."""
    d = dec(b)
    if d is None or d["relayed"]:
        return None
    c = bytearray(b)
    c[2] |= RELAYED_BIT
    return bytes(c)


class TurnRx:
    """Chi ascolta: segue i turni, scarta le copie doppie (diretta e ripetuta), conta i pacchetti persi."""

    def __init__(self):
        self.call = None
        self.seen = set()
        self.closed = True
        self.last_t = -1e9
        self.max_seq = -1
        self.lost = 0

    def feed(self, b, t):
        """Ritorna una lista di eventi: ('turno', nominativo|None), ('audio', seq, byte), ('doppio', seq), ('fine', nominativo, persi)."""
        d = dec(b)
        ev = []
        if d is None:
            return ev
        if not self.closed and t - self.last_t > GAP_S:
            ev.append(("fine", self.call, self._lost())); self.closed = True
        new = self.closed or (d["seq"] == 0 and 0 in self.seen and t - self.last_t >= 0.3)   # seq 0 gia' visto e non e' la copia ripetuta (entro 0,3 s): nuovo turno
        if new:
            if not self.closed:
                ev.append(("fine", self.call, self._lost()))
            self.seen, self.max_seq, self.closed = set(), -1, False
            self.call = d["call"] if d["start"] else None
            ev.append(("turno", self.call))
        if d["seq"] in self.seen:
            ev.append(("doppio", d["seq"]))
            return ev
        self.seen.add(d["seq"]); self.max_seq = max(self.max_seq, d["seq"]); self.last_t = t
        if d["start"] and self.call is None:
            self.call = d["call"]
            ev.append(("turno", self.call))
        ev.append(("audio", d["seq"], len(d["payload"])))
        if d["last"]:
            ev.append(("fine", self.call, self._lost())); self.closed = True
        return ev

    def _lost(self):
        return (self.max_seq + 1) - len(self.seen)


def simulate_relay(n_repeaters, p_mobile_rep=0.9, p_rep_far=0.9, p_mobile_far=0.0, packets=TURN_MAX_PACKETS, seed=1, one_per_turn=True):
    """Un turno da 30 s di un mobile; n ripetitori in copertura del mobile e fra loro; un ascoltatore lontano che sente solo i ripetitori (e il mobile con p_mobile_far).
    Ogni ripetitore sente il pacchetto con p_mobile_rep e sceglie uno slot da 20 ms (CAD: chi sente l'altro in aria rinuncia; due nello stesso slot collidono e nessuno arriva).
    one_per_turno=True (regola scelta): il primo che passa l'elezione diventa il ripetitore del turno e gli altri, sentita la sua copia RELAYED, tacciono fino a fine turno.
    one_per_turn=False: ogni pacchetto rifa' l'elezione a slot casuali (prima versione, peggiora con il numero di ripetitori).
    Ritorna (pacchetti consegnati all'ascoltatore lontano, collisioni, trasmissioni dei ripetitori)."""
    rnd = random.Random(seed)
    got, coll, tx = set(), 0, 0
    owner = None
    for s in range(packets):
        if rnd.random() < p_mobile_far:
            got.add(s)
        if one_per_turn and owner is not None:
            tx += 1
            if rnd.random() < p_mobile_rep and rnd.random() < p_rep_far:
                got.add(s)
            continue
        heard = [i for i in range(n_repeaters) if rnd.random() < p_mobile_rep]
        slots = {}
        for i in heard:
            slots.setdefault(rnd.randrange(RELAY_SLOTS), []).append(i)
        if not slots:
            continue
        w = slots[min(slots)]
        tx += len(w)
        if len(w) > 1:
            coll += 1
        else:
            owner = w[0] if one_per_turn else None
            if rnd.random() < p_rep_far:
                got.add(s)
    return len(got), coll, tx
