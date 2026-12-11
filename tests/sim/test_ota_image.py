"""La busta del firmware per l'OTA (tools/ota_image.py): confezione, verifica, riga di comando. python3 tests/sim/test_ota_image.py"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import ota_image as oi  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


key = bytes(range(16))
fw = bytes([0xE9]) + bytes((i * 7) & 0xFF for i in range(4999))
img = oi.pack(fw, oi.BOARDS["t3"], oi.ROLES["nodo"], 123, 100, "b7ff633", key)
check(len(img) == 96 + 5000 and img[:4] == b"VL3F" and oi.verify(img, key) == (True, "valida"), "busta firmata: 96 byte di intestazione + programma, valida")
h, err = oi.parse(img)
check(err is None and h["version"] == 123 and h["min_from"] == 100 and h["length"] == 5000 and h["tag"] == "b7ff633" and h["signed"], "intestazione letta: versione, minima, lunghezza, etichetta, firmata")
check(oi.verify(img, bytes(16))[1] == "firma sbagliata", "chiave di un altro nodo: firma sbagliata")
check(oi.verify(img, None)[0] is False, "senza chiave una busta firmata non si verifica")
b = bytearray(img); b[200] ^= 1
check(oi.verify(bytes(b), key)[1] == "CRC sbagliato", "un bit nel programma: CRC")
b = bytearray(img); b[9] ^= 1
check(oi.verify(bytes(b), key)[1] == "firma sbagliata", "un bit nella versione: la firma lo scopre")
check(oi.verify(oi.pack(fw, 1, 1, 5), None) == (True, "valida"), "busta non firmata: valida come forma (la regola del nodo la rifiuta)")
check(oi.parse(oi.pack(fw, 1, 1, 5)[:50])[1] == "troppo corta" and oi.parse(b"XXXX" + bytes(100))[1] == "non e' un firmware VoLoRa", "troppo corta e magic")
for bad, what in ((lambda: oi.pack(b"", 1, 1, 1), "vuoto"), (lambda: oi.pack(fw, 1, 1, 70000), "versione"), (lambda: oi.pack(bytes(oi.MAX_PAYLOAD + 1), 1, 1, 1), "troppo grande"), (lambda: oi.pack(fw, 1, 1, 1, tag="caffè"), "etichetta")):
    try:
        bad(); check(False, "rifiutato: " + what)
    except (ValueError, UnicodeEncodeError):
        check(True, "rifiutato: " + what)
tmp = tempfile.mkdtemp(); binp = os.path.join(tmp, "fw.bin"); outp = os.path.join(tmp, "fw.vl3f"); open(binp, "wb").write(fw)
r = subprocess.run([sys.executable, os.path.join(HERE, "..", "..", "tools", "ota_image.py"), "pack", binp, outp, "--version", "7", "--tag", "abc1234", "--key", key.hex()], capture_output=True, text=True)
check(r.returncode == 0 and "firmata" in r.stdout and open(outp, "rb").read() == oi.pack(fw, 1, 1, 7, 0, "abc1234", key), "riga di comando: pack")
r = subprocess.run([sys.executable, os.path.join(HERE, "..", "..", "tools", "ota_image.py"), "info", outp, "--key", key.hex()], capture_output=True, text=True)
check(r.returncode == 0 and "versione 7" in r.stdout and "valida" in r.stdout, "riga di comando: info e verifica")
print("OTA image: " + ("tutto ok" if not fails else f"{fails} falliti"))
sys.exit(1 if fails else 0)
