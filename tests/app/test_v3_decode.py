"""Prove del decodificatore SDR V3 (tools/sdr/v3_decode.py) con frame costruiti dal riferimento Python: python3 tests/app/test_v3_decode.py"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SDR = os.path.join(HERE, "..", "..", "tools", "sdr")
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
sys.path.insert(0, SDR)
import v3_decode as v  # noqa: E402
import frame_mesh as fm  # noqa: E402
import voce_standard as vs  # noqa: E402
import voce_diretta as vd  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


def audio(i):
    return bytes([(i * 7 + k) % 251 for k in range(192)])


def parity(g0, parts, last=False):
    x = bytearray(192)
    for a in parts:
        for i, b in enumerate(a):
            x[i] ^= b
    return bytes([fm.VERSION << 4 | fm.T_MESH, fm.SUB["VOCE"], 0x80, g0, len(parts), 1 if last else 0]) + bytes(x)


POS = {"loc": "JN53FU"}


def start_only(seq=0):
    return fm.enc_voce(0, seq, b"", start=True, call="IU5HJU", pos=POS)


def pkt(seq, last=False, relayed=False):
    return vs.enc(seq, audio(seq), "IU5HJU", POS, last=last, relayed=relayed)


def run(frames, codec=0, step=0.48):
    logs, got = [], []
    vo = v.Voice(codec, logs.append)
    t = 0.0
    for f in frames:
        t += step
        got += vo.feed(f, t)
    got += vo.tick(t + 10)
    return got, logs, vo


# turno completo: START senza audio + 7 pacchetti, con la parita' dei due gruppi
full = [start_only(), pkt(1), pkt(2), pkt(3), parity(0, [b"", audio(1), audio(2), audio(3)]), pkt(4), pkt(5), pkt(6), pkt(7, last=True), parity(4, [audio(i) for i in range(4, 8)], last=True)]
want = [audio(i) for i in range(1, 8)]
got, logs, vo = run(full)
check(got == want and vo.lost == 0 and any("IU5HJU" in s and "JN53FU" in s for s in logs), "turno completo: 7 pacchetti di audio in ordine, nominativo e posizione mostrati")
got, _, vo = run([f for f in full if f != pkt(2)])
check(got == want and vo.recovered == 1 and vo.lost == 0, "un pacchetto perso nel gruppo: rifatto con la parita', in ordine")
got, _, vo = run([f for f in full if f != start_only()])
check(got == want, "START perso: l'audio si sente lo stesso")
got, _, vo = run([f for f in full if f not in (pkt(1), pkt(2))])
check(got == [audio(i) for i in range(3, 8)] and vo.lost >= 1, "due persi nello stesso gruppo: si saltano e il resto arriva")
dup = []
for f in full:
    dup.append(f)
    r = vs.relay_copy(f)
    if r:
        dup.append(r)
got, _, _ = run(dup, step=0.2)
check(got == want, "copie del ripetitore (RELAYED) scartate")
got, logs, _ = run(full + full, step=0.48)
check(got == want + want and sum("TURNO" in s for s in logs) == 2, "due turni di seguito")
got, logs, _ = run([start_only(), pkt(1), pkt(2, last=True)], codec=1)
check(got == [] and any("non riprodotto" in s for s in logs), "audio di un altro codec: dichiarato e non riprodotto")
a12 = bytes(range(72))
got, _, _ = run([fm.enc_voce(1, 0, a12, start=True, last=True, call="IU5HJU", pos=POS)], codec=1)
check(got == [a12], "voce diretta a 1200")
frames700 = [bytes([i, i, i, 0x50]) for i in range(12)]
a700 = vd.pack_700c(frames700)
got, _, _ = run([fm.enc_voce(2, 0, a700, start=True, last=True, call="IU5HJU", pos=POS)], codec=2)
check(len(got) == 1 and v.to_codec2(got[0], 2) == b"".join(frames700), "voce diretta a 700C: 42 byte tornano 12 frame da 4")
t = fm.enc_testo("IU5HJU", POS, 5, "CIAO DA V3")
check("TESTO" in v.describe(t) and "CIAO DA V3" in v.describe(t) and "JN53FU" in v.describe(t), "frame TESTO descritto con testo e posizione")
check("non riconosciuto" in v.describe(b"\x01\x02\x03"), "frame sconosciuto dichiarato")
check(v.parse_line("t=1.0 crc=1 len=3 hex=010203") == (True, b"\x01\x02\x03") and v.parse_line("In ascolto su") is None, "righe di lora_rx")
lines = "".join(f"t=1 crc=1 len={len(f)} hex={f.hex()}\n" for f in [start_only(), pkt(1), pkt(2, last=True)])
r = subprocess.run([sys.executable, os.path.join(SDR, "v3_decode.py"), "--codec", "3200"], input=lines.encode(), capture_output=True, timeout=30)
check(r.returncode == 0 and r.stdout == audio(1) + audio(2) and b"IU5HJU" in r.stderr, "da riga di comando: audio su stdout, descrizioni su stderr")
print("V3_DECODE: " + ("tutto ok" if fails == 0 else f"{fails} FALLITE"))
sys.exit(1 if fails else 0)
