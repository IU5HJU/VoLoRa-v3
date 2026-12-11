#!/usr/bin/env python3
"""La busta del firmware per l'aggiornamento OTA del nodo V3 (docs/ota-nodo-v3.md): riferimento Python di firmware/v3/src/ota_image.h.
Intestazione di 96 byte + il programma (il .bin dell'ESP32 cosi' com'e'). Vettori per il C++: tests/vettori/ota.txt (tools/gen_vettori_firmware.py).

  python3 tools/ota_image.py pack firmware.bin busta.vl3f --version 123 --board t3 --role nodo --tag b7ff633 [--min-from 100] [--key CHIAVE_HEX_32]
  python3 tools/ota_image.py info busta.vl3f [--key CHIAVE_HEX_32]       mostra l'intestazione e verifica CRC, SHA-256 e (con la chiave) la firma

La chiave e' quella del sysop del nodo (32 cifre esadecimali, la stessa dei comandi firmati): una busta firmata vale per UN nodo. Senza chiave la busta non e' firmata e un nodo con la
regola di base (solo firmware firmato) la rifiuta."""
import argparse
import hashlib
import hmac
import struct
import sys
import zlib

HEADER = 96
MAGIC = b"VL3F"
FORMAT = 1
MAX_PAYLOAD = 1966080
BOARDS = {"t3": 1, "tbeam1278": 2, "tbeam1262": 3, "heltec": 4}
ROLES = {"nodo": 1, "mobile": 2}


def pack(payload, board, role, version, min_from=0, tag="", key=None):
    if not payload or len(payload) > MAX_PAYLOAD:
        raise ValueError("lunghezza del programma non valida")
    if not 0 <= version <= 0xFFFF or not 0 <= min_from <= 0xFFFF:
        raise ValueError("versione fuori campo")
    t = tag.encode("ascii")[:8]
    if any(c < 0x20 or c > 0x7E for c in t):
        raise ValueError("etichetta non ASCII")
    h = bytearray(HEADER)
    h[0:4] = MAGIC
    h[4] = FORMAT
    h[5] = board
    h[6] = role
    h[7] = 1 if key is not None else 0
    struct.pack_into(">HHII", h, 8, version, min_from, len(payload), zlib.crc32(payload) & 0xFFFFFFFF)
    h[20:20 + len(t)] = t
    h[32:64] = hashlib.sha256(payload).digest()
    if key is not None:
        h[64:96] = hmac.new(key, bytes(h[0:64]), hashlib.sha256).digest()
    return bytes(h) + payload


def parse(b):
    """(campi, errore): errore e' None se l'intestazione e' ben formata."""
    if len(b) < HEADER:
        return None, "troppo corta"
    if b[0:4] != MAGIC:
        return None, "non e' un firmware VoLoRa"
    if b[4] != FORMAT:
        return None, "formato sconosciuto"
    if b[28:32] != b"\0\0\0\0" or b[7] & ~1:
        return None, "campi riservati non a zero"
    version, min_from, length, crc = struct.unpack_from(">HHII", b, 8)
    if length == 0:
        return None, "lunghezza non valida"
    if length > MAX_PAYLOAD:
        return None, "non sta nella partizione"
    return dict(board=b[5], role=b[6], signed=bool(b[7] & 1), version=version, min_from=min_from, length=length, crc=crc, tag=bytes(b[20:28]).rstrip(b"\0").decode("ascii", "replace"), sha=bytes(b[32:64]), sig=bytes(b[64:96])), None


def verify(b, key=None):
    """Controlla CRC, SHA-256 e firma (se c'e' la chiave). Ritorna (ok, messaggio)."""
    h, err = parse(b)
    if err:
        return False, err
    p = b[HEADER:HEADER + h["length"]]
    if len(p) != h["length"]:
        return False, "troppo corta"
    if p[0] != 0xE9:
        return False, "non e' un'immagine ESP32"
    if zlib.crc32(p) & 0xFFFFFFFF != h["crc"]:
        return False, "CRC sbagliato"
    if hashlib.sha256(p).digest() != h["sha"]:
        return False, "SHA-256 sbagliato"
    if h["signed"]:
        if key is None:
            return False, "firmata: serve la chiave per controllarla"
        if not hmac.compare_digest(hmac.new(key, b[0:64], hashlib.sha256).digest(), h["sig"]):
            return False, "firma sbagliata"
    return True, "valida"


def _key(s):
    if s is None:
        return None
    k = bytes.fromhex(s)
    if len(k) != 16:
        raise SystemExit("la chiave ha 32 cifre esadecimali")
    return k


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("pack")
    p.add_argument("bin"); p.add_argument("out")
    p.add_argument("--version", type=int, required=True); p.add_argument("--board", choices=sorted(BOARDS), default="t3"); p.add_argument("--role", choices=sorted(ROLES), default="nodo")
    p.add_argument("--tag", default=""); p.add_argument("--min-from", type=int, default=0); p.add_argument("--key")
    i = sub.add_parser("info")
    i.add_argument("file"); i.add_argument("--key")
    a = ap.parse_args(argv)
    if a.cmd == "pack":
        data = open(a.bin, "rb").read()
        out = pack(data, BOARDS[a.board], ROLES[a.role], a.version, a.min_from, a.tag, _key(a.key))
        open(a.out, "wb").write(out)
        print(f"scritta {a.out}: {len(out)} byte, versione {a.version}, {'firmata' if a.key else 'NON firmata'}")
        return 0
    b = open(a.file, "rb").read()
    h, err = parse(b)
    if err:
        print("non valida:", err)
        return 1
    print(f"versione {h['version']} (da {h['min_from'] or 'qualunque'}), scheda {h['board']}, ruolo {h['role']}, {h['length']} byte, etichetta {h['tag']!r}, {'firmata' if h['signed'] else 'non firmata'}")
    ok, msg = verify(b, _key(a.key))
    print("verifica:", msg)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
