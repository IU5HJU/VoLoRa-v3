#!/usr/bin/env python3
"""Decodifica dei frame VoLoRa V3 ricevuti con la chiavetta SDR. Legge su stdin le righe di lora_rx.py (`t=... crc=... len=... hex=...`), descrive ogni frame su
stderr e scrive su stdout i frame Codec2 della voce (standard e diretta), in ordine, da passare a c2dec.

Voce (docs/voce-standard-v3.md, firmware/v3/src/voice_direct.h): copie ripetute (RELAYED) e doppie scartate; un pacchetto perso per gruppo di 4 si rifa' con la
parita' XOR (solo voce standard); il START senza audio vale zero nello XOR. Solo LoRa: i gradini FSK (R0-R2: dati, immagini, G.711) non si ricevono con gr-lora_sdr.
Provato sul PC (tests/app/test_v3_decode.py); NON provato in aria."""
import argparse
import os
import select
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import frame_mesh as fm  # noqa: E402
import voce_diretta as vd  # noqa: E402

CODECS = {"3200": 0, "1200": 1, "700C": 2}           # codec di c2dec -> modo nel flag del frame
MODE_NAMES = {0: "3200", 1: "1200", 2: "700C", 3: "G.711", 4: "G.711"}
AUDIO_LEN = {0: 192, 1: 72, 2: 42}
F_PARITY, F_RADIO_ONLY, F_RELAYED = 0x80, 0x40, 0x20
GAP_S = 1.5                                          # silenzio che chiude un turno
WAIT_PKTS = 5                                        # quanti pacchetti successivi si aspettano prima di rinunciare a uno mancante


def parse_line(line):
    """(crc_ok, byte) da una riga di lora_rx.py; None se non e' una riga di pacchetto."""
    f = dict(p.split("=", 1) for p in line.split() if "=" in p)
    try:
        return f["crc"] == "1", bytes.fromhex(f["hex"])
    except (KeyError, ValueError):
        return None


def is_voice(b):
    return len(b) >= 4 and b[0] == (fm.VERSION << 4 | fm.T_MESH) and b[1] == fm.SUB["VOCE"]


def is_parity(b):
    return is_voice(b) and len(b) == 198 and b[2] & F_PARITY and not b[2] & 0x1F and 2 <= b[4] <= 4


def decode_voice(b):
    """Frame voce senza i bit RELAYED e «solo radio» (che si riportano a parte); None se non e' un frame voce valido."""
    if not is_voice(b) or b[2] & F_PARITY:
        return None
    c = bytearray(b)
    c[2] &= ~(F_RELAYED | F_RADIO_ONLY) & 0xFF
    d = fm.decode(bytes(c))
    if d is None or d.get("nome") != "VOCE":
        return None
    d["relayed"], d["radio_only"] = bool(b[2] & F_RELAYED), bool(b[2] & F_RADIO_ONLY)
    return d


def pos_text(p):
    return p["loc"] if "loc" in p else f"{p['lat']:.5f},{p['lon']:.5f}"


def describe(b):
    """Una riga leggibile per qualunque frame V3 (voce a parte)."""
    d = fm.decode(b)
    if d is None:
        return f"frame non riconosciuto ({len(b)} byte): {b[:16].hex(' ')}{' ...' if len(b) > 16 else ''}"
    parts = [d["nome"], f"{len(b)} byte"]
    for k, v in d.items():
        if k in ("nome", "len"):
            continue
        if k == "pos" and isinstance(v, dict):
            v = pos_text(v)
        elif isinstance(v, (bytes, bytearray)):
            v = f"<{len(v)} byte>"
        parts.append(f"{k}={v}")
    return "  ".join(str(x) for x in parts)


class Voice:
    """Segue i turni di voce e restituisce l'audio in ordine. `codec` = modo da riprodurre (0, 1, 2) oppure None (nessun audio)."""

    def __init__(self, codec, log):
        self.codec, self.log = codec, log
        self._reset()
        self.closed = True

    def _reset(self):
        self.call = None
        self.slots, self.par = {}, {}                # seq -> audio (b'' = START senza audio); g0 -> frame di parita'
        self.next = 0
        self.mode = None
        self.last_seq = None                         # sequenza del pacchetto con il flag di fine
        self.last_t = -1e9
        self.lost = self.recovered = 0
        self.closed = False
        self.wrong_mode = False

    def feed(self, b, t):
        """Un frame voce (dati o parita'). Ritorna la lista dei blocchi audio pronti (byte del modo)."""
        out = self.tick(t)
        if is_parity(b):
            if not self.closed:
                self.par[b[3]] = b
                self.last_t = t
                out += self._release()
            return out
        d = decode_voice(b)
        if d is None:
            self.log(describe(b))
            return out
        seq = d["seq"]
        if self.closed and d["relayed"] and seq in self.slots and t - self.last_t < GAP_S:
            return out                               # copia del ripetitore di un turno appena chiuso: non ne apre un altro
        new = self.closed or (seq == 0 and 0 in self.slots and t - self.last_t >= 0.3 and not d["relayed"])
        if new:
            if not self.closed:
                out += self.end()
            self._reset()
            self.mode = d["mode"]
            self.log(f"--- TURNO di voce ({MODE_NAMES.get(d['mode'], '?')}){'  solo radio' if d['radio_only'] else ''}")
            if seq > 1:
                self.next = seq                      # agganciato a meta' turno
        if d["start"] and self.call != d["call"]:
            self.call = d["call"]
            self.log(f"    {d['call']}  posizione {pos_text(d['pos'])}" + ("  (copia del ripetitore)" if d["relayed"] else ""))
        if seq in self.slots or seq < self.next:
            return out                               # doppione (diretta + ripetuta)
        audio = d["payload"]
        if audio and d["mode"] != self.codec and not self.wrong_mode:
            self.wrong_mode = True
            self.log(f"    audio {MODE_NAMES.get(d['mode'], '?')}: non riprodotto con questa scelta")
        self.slots[seq] = audio
        self.last_t = t
        if d["last"]:
            self.last_seq = seq
        out += self._release()
        if self.last_seq is not None and self.next > self.last_seq:
            out += self.end()
        return out

    def _recover(self, seq):
        """Rifa' il pacchetto `seq` se e' l'unico che manca nel suo gruppo di parita'."""
        for g0, p in self.par.items():
            group = range(g0, g0 + p[4])
            if seq not in group or [k for k in group if k not in self.slots] != [seq]:
                continue
            x = bytearray(p[6:198])
            for k in group:
                if k != seq:
                    a = self.slots[k]
                    if a and len(a) != 192:
                        return False
                    for i, v in enumerate(a):
                        x[i] ^= v
            self.slots[seq] = bytes(x) if any(x) else b""
            self.recovered += 1
            return True
        return False

    def _release(self, force=False):
        out = []
        while self.slots:
            n = self.next
            if n in self.slots or self._recover(n):
                a = self.slots[n]
                if a and self.mode == self.codec and len(a) == AUDIO_LEN.get(self.codec):
                    out.append(a)
                self.next += 1
                continue
            later = [s for s in self.slots if s > n]
            if not later or (not force and len(later) < WAIT_PKTS):
                break
            self.lost += 1
            self.next += 1
        return out

    def end(self):
        if self.closed:
            return []
        out = self._release(force=True)
        self.closed = True
        self.log(f"--- fine turno{' di ' + self.call if self.call else ''}: persi {self.lost}, rifatti con la parita' {self.recovered}")
        return out

    def tick(self, t):
        return self.end() if not self.closed and t - self.last_t > GAP_S else []


def to_codec2(audio, codec):
    """Byte da dare a c2dec: a 700C i 42 byte compatti tornano 12 frame da 4 byte."""
    return b"".join(vd.unpack_700c(audio)) if codec == 2 else audio


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--codec", choices=list(CODECS) + ["nessuno"], default="nessuno", help="audio da scrivere su stdout")
    a = ap.parse_args(argv)
    codec = CODECS.get(a.codec)

    def log(s):
        print(time.strftime("%H:%M:%S ") + s, file=sys.stderr, flush=True)

    voice = Voice(codec, log)

    def play(chunks):
        for c in chunks:
            if codec is not None:
                sys.stdout.buffer.write(to_codec2(c, codec))
        if chunks:
            sys.stdout.buffer.flush()

    fd, buf = sys.stdin.fileno(), b""
    while True:
        if not select.select([fd], [], [], 0.2)[0]:
            play(voice.tick(time.monotonic()))
            continue
        chunk = os.read(fd, 65536)
        if not chunk:
            break
        buf += chunk
        *lines, buf = buf.split(b"\n")
        for line in lines:
            r = parse_line(line.decode("ascii", "replace"))
            if r is None:
                continue
            ok, pkt = r
            if not ok:
                log(f"pacchetto con CRC errato ({len(pkt)} byte)")
            elif is_voice(pkt):
                play(voice.feed(pkt, time.monotonic()))
            else:
                log(describe(pkt))
    play(voice.end())


if __name__ == "__main__":
    try:
        main()
    except (KeyboardInterrupt, BrokenPipeError):
        pass
