"""Ponte della voce fra i nodi v2 e i nodi V3 dentro il reflector (decisione 09/12/2026, docs/reflector-v3.md punto 12). Riferimento in Python, STUDIO: nessuna prova su schede.

L'audio e' lo stesso: il modo 4 della v2 (Codec2 3200: 12 frame da 16 byte = 192 byte per pacchetto) e il frame VOCE 14/13 della voce standard V3 (modo 0: 192 byte) portano gli stessi byte,
quindi il ponte NON ricodifica: cambia solo l'intestazione. Nessuna modifica ai formati v2 (la v2 non si modifica); il V3 e' quello gia' deciso (tools/voce_standard.py).

v2 -> V3 (V2ToV3): il pacchetto START della v2 (nominativo e posizione, senza audio) si ricorda e va nel primo frame V3 con l'audio (seq 0); il frame V3 porta START con nominativo e
  posizione ogni 10 pacchetti (come la voce standard); la parita' XOR della v2 si scarta; END diventa il flag ultimo; RELAYED (bit 5) sempre acceso: il nodo che trasmette la copia in aria non
  deve farla ripetere da altri ripetitori.
V3 -> v2 (V3ToV2): il primo frame V3 di un turno (START, seq 0) diventa un pacchetto START v2 (nominativo, posizione, senza audio, flag NOFEC) e poi un pacchetto di audio per frame; i frame START
  successivi non portano nulla di piu'; senza parita' (flag NOFEC: chi riceve non la aspetta); l'ultimo frame porta END. Il flag RELAYED lo aggiunge il reflector, come per ogni pacchetto v2."""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import frame_mesh as fm  # noqa: E402
import voce_standard as vs  # noqa: E402

MODE_V2 = 4                    # Codec2 3200 della v2
FLAG_START, FLAG_END, FLAG_PARITY, FLAG_CALLSIGN, FLAG_NOFEC, FLAG_POSITION = 1, 2, 4, 8, 16, 32
FRAME_V2 = 16                  # byte di un frame Codec2 3200 da 40 ms nella v2
MAX_PAYLOAD = vs.AUDIO_BYTES   # 192
NO_POSITION = {"loc": "AA00aa"}   # segnaposto per un nodo v2 che non trasmette la posizione (la v2 ha la posizione spenta di base): angolo del reticolo, non un luogo vero


def locator_center(loc):
    """Centro di un locatore a 6 caratteri (per esempio JN53ab): lat, lon in gradi."""
    loc = loc.upper()
    lon = (ord(loc[0]) - 65) * 20 + int(loc[2]) * 2 + (ord(loc[4]) - 65) / 12.0 + 1 / 24.0 - 180.0
    lat = (ord(loc[1]) - 65) * 10 + int(loc[3]) + (ord(loc[5]) - 65) / 24.0 + 1 / 48.0 - 90.0
    return lat, lon


def pos_v3_to_v2(pos):
    """Posizione V3 (dizionario) -> 7 byte della v2: stato (bit 0: da GPS) + lat 24 bit + lon 24 bit. Il locatore diventa il suo centro."""
    if pos.get("lat") is not None:
        lat, lon, gps = pos["lat"], pos["lon"], 1
    else:
        lat, lon = locator_center(pos["loc"]); gps = 0
    la = min(max(round((lat + 90.0) / 180.0 * (1 << 24)), 0), (1 << 24) - 1)
    lo = min(max(round((lon + 180.0) / 360.0 * (1 << 24)), 0), (1 << 24) - 1)
    return bytes([gps]) + la.to_bytes(3, "big") + lo.to_bytes(3, "big")


def pos_v2_to_v3(b):
    """7 byte v2 -> posizione V3 (lat/lon)."""
    return {"lat": int.from_bytes(b[1:4], "big") / (1 << 24) * 180.0 - 90.0, "lon": int.from_bytes(b[4:7], "big") / (1 << 24) * 360.0 - 180.0}


def parse_v2_voice(p):
    """Pacchetto v2 di voce (modo 4): dizionario con flag, sessione, seq, nominativo, posizione (7 byte o None) e audio; None se non valido."""
    if len(p) < 5 or (p[0] >> 4) != 2 or (p[0] & 15) != MODE_V2:
        return None
    fl = p[4]
    d = {"session": (p[1] << 8) | p[2], "seq": p[3], "flags": fl, "call": "", "pos": None}
    o = 5
    if fl & FLAG_CALLSIGN:
        if o >= len(p):
            return None
        n = p[o]; o += 1
        if not 1 <= n <= 8 or o + n > len(p):
            return None
        d["call"] = p[o:o + n].decode("ascii", "replace"); o += n
    if fl & FLAG_POSITION:
        if o + 7 > len(p):
            return None
        d["pos"] = bytes(p[o:o + 7]); o += 7
    if fl & 64:                                        # TOTAL: solo nei messaggi, non nella voce in tempo reale
        o += 1
    d["audio"] = bytes(p[o:])
    if len(d["audio"]) % FRAME_V2 or len(d["audio"]) > MAX_PAYLOAD:
        return None                                    # un payload che non e' multiplo di 16 byte e' scartato dalla v2
    return d


def enc_v2_voice(session, seq, flags, audio=b"", call="", pos=None):
    b = bytearray([(2 << 4) | MODE_V2, session >> 8 & 255, session & 255, seq & 127, flags])
    if flags & FLAG_CALLSIGN:
        c = call.encode("ascii"); b += bytes([len(c)]) + c
    if flags & FLAG_POSITION:
        b += pos
    return bytes(b + audio)


class V2ToV3:
    """Un turno della v2 che entra nel V3. feed() ritorna i frame V3 (gia' con RELAYED)."""

    def __init__(self):
        self.session = None
        self.call = None
        self.pos = None
        self.seq = 0
        self.call_sent = False

    def feed(self, p):
        d = parse_v2_voice(p)
        if d is None or d["flags"] & FLAG_PARITY:
            return []
        fl = d["flags"]
        if d["session"] != self.session or fl & FLAG_START:      # un turno nuovo: sessione diversa, o START
            self.session, self.seq = d["session"], 0
            self.call = d["call"] or None
            self.pos = pos_v2_to_v3(d["pos"]) if d["pos"] else None
            self.call_sent = False
        if d["call"] and self.call is None:            # il START e' andato perso: il nominativo arriva da un altro pacchetto della v2 (ogni 10, o il END)
            self.call = d["call"]
            if d["pos"]:
                self.pos = pos_v2_to_v3(d["pos"])
        pos = self.pos if self.pos is not None else NO_POSITION     # posizione spenta sul nodo v2: il frame V3 la vuole, si mette il segnaposto
        if fl & FLAG_START and not fl & FLAG_END and not d["audio"]:
            if self.call is None:
                return []
            b = bytearray(fm.enc_voce(vs.MODE, 0, b"", start=True, last=False, call=self.call, pos=pos))   # lo START della v2 (senza audio) diventa uno START V3 senza audio (22 byte), pacchetto 0
            b[2] |= vs.RELAYED_BIT
            self.seq, self.call_sent = 1, True
            return [bytes(b)]
        last = bool(fl & FLAG_END)
        if self.seq == 0 and last and not d["audio"]:
            self.session = None
            return []                                  # fine di un turno mai iniziato
        start = self.call is not None and (not self.call_sent or self.seq == 1 or self.seq % vs.START_EVERY == 0 or last)       # nominativo: nel primo frame se non e' ancora uscito, ogni 10 e nell'ultimo
        if start:
            self.call_sent = True
        b = bytearray(fm.enc_voce(vs.MODE, self.seq & 255, d["audio"], start=start, last=last, call=self.call, pos=pos))
        b[2] |= vs.RELAYED_BIT
        self.seq += 1
        if last:
            self.session, self.call, self.pos, self.seq = None, None, None, 0
        return [bytes(b)]


class V3ToV2:
    """Un turno della voce standard V3 che entra nella v2. feed() ritorna i pacchetti v2 (senza RELAYED: lo aggiunge il reflector)."""

    def __init__(self, rng=None):
        self.rng = rng or random.Random()
        self.session = None
        self.next_seq = 0
        self.last_v3 = -1

    def feed(self, b):
        d = vs.dec(b)
        if d is None or d["relayed"]:
            return []
        out = []
        new = self.session is None or (d["seq"] == 0 and d["start"])
        if new:
            self.session = self.rng.getrandbits(16)
            self.next_seq, self.last_v3 = 0, -1
            if d["start"]:
                out.append(enc_v2_voice(self.session, 0, FLAG_START | FLAG_CALLSIGN | FLAG_POSITION | FLAG_NOFEC, call=d["call"], pos=pos_v3_to_v2(d["pos"])))
                self.next_seq = 1
        if d["seq"] <= self.last_v3:
            return out                                 # copia doppia
        self.last_v3 = d["seq"]
        audio = d["payload"][:len(d["payload"]) // FRAME_V2 * FRAME_V2]
        if len(audio) > MAX_PAYLOAD:
            audio = audio[:MAX_PAYLOAD]
        fl = FLAG_NOFEC | (FLAG_END if d["last"] else 0)
        if audio or d["last"]:
            out.append(enc_v2_voice(self.session, self.next_seq, fl, audio))
            self.next_seq += 1
        if d["last"]:
            self.session = None
        return out
