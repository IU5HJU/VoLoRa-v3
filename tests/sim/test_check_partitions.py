"""Prova di tools/check_partitions.py: le impostazioni (nvs a 0x9000) restano al loro posto fra un firmware e l'altro.   python3 -I tests/sim/test_check_partitions.py"""
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "..", "tools", "check_partitions.py")
E = struct.Struct("<HBBLL16sL")
fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


def table(rows):
    return b"".join(E.pack(0x50AA, t, s, o, z, n.encode(), 0) for n, t, s, o, z in rows)


def run(data):
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as f:
        f.write(data)
    try:
        r = subprocess.run([sys.executable, "-I", TOOL, f.name], capture_output=True, text=True)
    finally:
        os.unlink(f.name)
    return r.returncode, r.stdout


MIN_SPIFFS = [("nvs", 1, 2, 0x9000, 0x5000), ("otadata", 1, 0, 0xE000, 0x2000), ("app0", 0, 0x10, 0x10000, 0x1E0000), ("app1", 0, 0x11, 0x1F0000, 0x1E0000)]    # nodo
HUGE_APP = [("nvs", 1, 2, 0x9000, 0x5000), ("otadata", 1, 0, 0xE000, 0x2000), ("app0", 0, 0x10, 0x10000, 0x300000)]                                            # mobile
for nome, rows in (("min_spiffs (nodo)", MIN_SPIFFS), ("huge_app (mobile)", HUGE_APP)):
    rc, out = run(table(rows))
    check(rc == 0, "tabella %s: nvs, otadata e app0 al posto giusto" % nome)
rc, out = run(table([("nvs", 1, 2, 0x10000, 0x5000)] + MIN_SPIFFS[1:]))
check(rc == 1 and "nvs" in out and "ERRORE" in out, "nvs spostata: il controllo fallisce (aggiornare cancellerebbe le impostazioni)")
rc, out = run(table([MIN_SPIFFS[0], ("otadata", 1, 0, 0xF000, 0x2000)] + MIN_SPIFFS[2:]))
check(rc == 1, "otadata spostata: fallisce")
rc, out = run(table(MIN_SPIFFS[:2] + [("app0", 0, 0x10, 0x20000, 0x1E0000)]))
check(rc == 1 and "app0" in out, "programma che non parte da 0x10000: fallisce")
rc, out = run(table(MIN_SPIFFS[1:]))
check(rc == 1 and "manca la partizione nvs" in out, "nvs mancante: fallisce")
print("partizioni: tutte le prove passate" if not fails else "partizioni: %d FALLITE" % fails)
sys.exit(1 if fails else 0)
