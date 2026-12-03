#!/usr/bin/env python3
"""Sysop dell'app (site/sysop.js): rigenera i vettori con il codice DELLA v2 (third_party/VoLoRa-v2, non modificato), li confronta con tests/sysop/vettori.txt e lancia la prova in node."""
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
V = os.path.join(ROOT, "third_party", "VoLoRa-v2", "lib", "voicecore")
fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


if not os.path.exists(os.path.join(V, "sysop.cpp")):
    print("manca il submodule della v2: git submodule update --init")
    sys.exit(1)
with tempfile.TemporaryDirectory() as d:
    exe = os.path.join(d, "gen")
    r = subprocess.run(["g++", "-std=c++17", "-I", V, os.path.join(ROOT, "tests/sysop/gen_sysop_vectors.cpp")] + [os.path.join(V, f) for f in ("packet.cpp", "sysop.cpp", "sha256.cpp", "position.cpp")] + ["-o", exe], capture_output=True, text=True)
    check(r.returncode == 0, "il generatore dei vettori compila con il codice della v2" + ("" if r.returncode == 0 else ": " + r.stderr[:300]))
    out = subprocess.run([exe], capture_output=True, text=True).stdout
with open(os.path.join(ROOT, "tests/sysop/vettori.txt")) as f:
    check(f.read() == out, "tests/sysop/vettori.txt e' quello generato dal codice della v2 (160 righe)")
r = subprocess.run(["node", os.path.join(ROOT, "tests/sysop/test_sysop_js.js")], capture_output=True, text=True)
print(r.stdout.strip())
check(r.returncode == 0, "il Sysop JavaScript firma e verifica come la v2")
print("tutte le prove passate" if not fails else "%d prove fallite" % fails)
sys.exit(1 if fails else 0)
