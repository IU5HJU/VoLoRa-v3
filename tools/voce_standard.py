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
RADIO_ONLY_BIT = 0x40      # bit 6 del flag (09/12/2026): «solo radio», i nodi ripetono in aria e non portano la voce in rete (come NET spento per gli oggetti); la voce diretta lo scarta
RELAY_SLOT_S = 0.020       # un ripetitore sceglie uno di RELAY_SLOTS intervalli da 20 ms dopo la fine del frame (CAD: chi sente l'altro in aria rinuncia)
RELAY_SLOTS = 6


def enc(seq, audio, call, pos, last=False, relayed=False, rssi=0, snr=0, loss_pct=0, heard=0, radio_only=False):
    """Pacchetto della voce standard: START ogni START_EVERY pacchetti (e nel primo)."""
    if len(audio) != AUDIO_BYTES and not last:
        raise ValueError("audio di %d byte" % AUDIO_BYTES)
    start = seq % START_EVERY == 0
    b = bytearray(fm.enc_voce(MODE, seq, audio, start=start, last=last, call=call, pos=pos, rssi=rssi, snr=snr, loss_pct=loss_pct, proposed=0, heard=heard))
    if relayed:
        b[2] |= RELAYED_BIT
    if radio_only:
        b[2] |= RADIO_ONLY_BIT
    return bytes(b)


def dec(b):
    """Decodifica; None se non e' un pacchetto della voce standard (altro modo, troncato, bit riservati)."""
    if len(b) < 4:
        return None
    relayed = bool(b[2] & RELAYED_BIT)
    radio_only = bool(b[2] & RADIO_ONLY_BIT)
    c = bytearray(b)
    c[2] &= ~(RELAYED_BIT | RADIO_ONLY_BIT) & 0xFF
    d = fm.decode(bytes(c))
    if d is None or d["nome"] != "VOCE" or d["mode"] != MODE:
        return None
    d["relayed"] = relayed
    d["radio_only"] = radio_only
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


# ------------------------------------------------------------------------------------------------ ripetitore ISO (decisioni del 08/12/2026)
CANALE_BW_HZ = 250_000     # due canali con frequenze a meno di questa distanza si sovrappongono (LoRa a 250 kHz)
NODO_TTL_S = 1800          # un nodo sentito negli ultimi 30 minuti conta come vicino
ID_EVERY_S = 600           # identificazione del nodo: ogni 10 minuti mentre lavora
ID_END_QSO_S = 30          # e dopo 30 s senza turni (fine conversazione)
WIN_TTL_S = 300            # il vincitore di un nominativo resta tale per 5 minuti
WIN_HYST_DB = 3.0          # e finche' un altro nodo non lo supera di 3 dB
ELEZ_W_S = 0.200           # finestra del ritardo per qualita' (decisione del 23/11/2026)
ELEZ_DB = 20.0             # intervallo di qualita' coperto dalla finestra


def conflitti(mia_freq_hz, sentiti, now):
    """Regola dell'autore: due ripetitori che si ascoltano non stanno sulla stessa frequenza. `sentiti` = [(nominativo del nodo, frequenza in Hz dal suo frame NODO, istante dell'ultimo ascolto)].
    Ritorna i nominativi dei nodi sentiti di recente su un canale che si sovrappone al mio: il nodo li segnala (OLED, seriale, app) e NON ripete la voce finche' il sysop non cambia canale."""
    return sorted({c for c, f, t in sentiti if now - t <= NODO_TTL_S and abs(f - mia_freq_hz) < CANALE_BW_HZ})


def ritardo_elezione(margine_db):
    """Ritardo prima di ripetere un turno a riposo: il segnale migliore parte per primo (0 con 20 dB o piu' di margine, 200 ms con 0 dB o meno)."""
    q = max(0.0, min(ELEZ_DB, margine_db))
    return ELEZ_W_S * (1.0 - q / ELEZ_DB)


class Identificazione:
    """Quando il nodo si identifica col proprio /N: ogni 10 minuti dall'inizio dell'attivita' (o dall'ultima identificazione) e a fine conversazione (30 s senza turni), mai se non ha ripetuto nulla."""

    def __init__(self):
        self.last_id = -1e9
        self.inizio = 0.0
        self.last_turn_end = None
        self.attivo = False

    def turno_finito(self, t):
        if not self.attivo:
            self.inizio = t
        self.last_turn_end = t; self.attivo = True

    def da_fare(self, now):
        if not self.attivo:
            return False
        if now - max(self.last_id, self.inizio) >= ID_EVERY_S:
            return True
        return self.last_turn_end is not None and now - self.last_turn_end >= ID_END_QSO_S and self.last_id < self.last_turn_end

    def fatto(self, now):
        self.last_id = now
        if self.last_turn_end is not None and now - self.last_turn_end >= ID_END_QSO_S:
            self.attivo = False


class Memoria:
    """Chi ha vinto l'ultima volta per ogni nominativo: resta il vincitore per 5 minuti e finche' un altro non lo supera di 3 dB. Non si cambia nodo a meta' turno."""

    def __init__(self, me):
        self.me = me
        self.v = {}   # nominativo -> (nodo vincitore, margine, istante)

    def deve_ripetere(self, call, mio_margine, altri, now, turno_in_corso=False):
        """altri = {nodo: margine} dei nodi di cui il mio ascolto (o il voto) conosce il margine. True se tocca a me."""
        w = self.v.get(call)
        if w and (now - w[2] > WIN_TTL_S):
            w = None
        if turno_in_corso and w:
            return w[0] == self.me
        cand = dict(altri); cand[self.me] = mio_margine
        if w and w[0] in cand:
            best = max((n for n in cand if n != w[0]), key=lambda n: cand[n], default=None)
            win = w[0] if best is None or cand[best] <= cand[w[0]] + WIN_HYST_DB else best
        else:
            win = max(cand, key=lambda n: (cand[n], -ord(n[-1]) if n else 0))
        self.v[call] = (win, cand[win], now)
        return win == self.me
