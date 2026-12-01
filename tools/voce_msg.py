#!/usr/bin/env python3
"""Messaggio vocale come oggetto V3 (decisioni del 02/12/2026, docs/messaggi-v3.md): Codec2 a 3200 bit/s = 8 byte ogni 20 ms.
Oggetto (tipo OBJ_VOICE = 3) fatto di pezzi da 16 byte: il pezzo 0 e' l'intestazione (modo Codec2, numero di frame), i pezzi successivi portano 2 frame ciascuno (40 ms).
Al massimo 4096 pezzi (64 kB, il tetto del progetto): 4095 pezzi di audio = 8190 frame = 163,8 s. Ascolto di un messaggio incompleto: dall'inizio fino al primo pezzo mancante.
Riferimento Python di firmware/v3/src/voice_msg.h."""
import math

PIECE = 16
FRAME_BYTES = 8
FRAME_MS = 20
FRAMES_PER_PIECE = 2
CODEC2_3200 = 1
MAX_PIECES = 4096
MAX_FRAMES = (MAX_PIECES - 1) * FRAMES_PER_PIECE      # 8190


def n_pieces(nframes):
    return 1 + math.ceil(nframes / FRAMES_PER_PIECE)


def pack(frames, codec=CODEC2_3200):
    """frames = lista di blocchi da 8 byte. Ritorna l'oggetto (multiplo di 16 byte). ValueError se vuoto, con frame di lunghezza sbagliata o oltre il tetto."""
    n = len(frames)
    if not 1 <= n <= MAX_FRAMES or any(len(f) != FRAME_BYTES for f in frames):
        raise ValueError("da 1 a %d frame da %d byte" % (MAX_FRAMES, FRAME_BYTES))
    head = bytes([codec]) + n.to_bytes(2, "big") + bytes(PIECE - 3)
    body = b"".join(frames)
    body += bytes(-len(body) % PIECE)
    return head + body


def parse_header(piece0):
    """Ritorna (codec, nframes) o None se l'intestazione non e' valida (codec sconosciuto, zero frame, riservati non a zero, oltre il tetto)."""
    if len(piece0) != PIECE or piece0[0] != CODEC2_3200 or any(piece0[3:]):
        return None
    n = int.from_bytes(piece0[1:3], "big")
    if not 1 <= n <= MAX_FRAMES:
        return None
    return piece0[0], n


def playable_frames(header, have):
    """Frame ascoltabili da un messaggio ricevuto in parte: `have[p]` = il pezzo p c'e'. Serve l'intestazione (pezzo 0); si arriva fino al primo pezzo mancante."""
    h = parse_header(header)
    if h is None or not have or not have[0]:
        return 0
    n = h[1]
    k = 0
    while 1 + k < len(have) and have[1 + k] and 1 + k < n_pieces(n):
        k += 1
    return min(n, k * FRAMES_PER_PIECE)


def duration_ms(nframes):
    return nframes * FRAME_MS
