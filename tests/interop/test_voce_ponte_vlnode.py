"""Il ponte della voce con un VERO nodo v2 (`vlnode` del submodule) che riceve: un nodo V3 (refl_client_cli, capacita' VOCE) manda una voce V3 al reflector C++ con la patch V3 (modo voce 4) e il vlnode della v2
la riceve tradotta in pacchetti del modo 4, validati dal codice vero della v2 (decodePacket: un payload che non e' multiplo di 16 byte sarebbe scartato), con nominativo, END e RELAYED, senza firme errate.
(Il vlnode della v2 trasmette solo voce del modo 1: la direzione v2 -> V3 con il modo 4 e' provata in test_voce_ponte_nodo.py con pacchetti v2 costruiti a mano.)
STUDIO: PC, nessuna scheda.   python3 tests/interop/test_voce_ponte_vlnode.py"""
import os
import random
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import voce_standard as vs  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


src = os.path.join(ROOT, "third_party", "VoLoRa-v2")
if not os.path.exists(os.path.join(src, "tools", "vlnode.cpp")) or not shutil.which("g++") or not shutil.which("make"):
    print("salto: manca il submodule della v2 o il compilatore")
    sys.exit(0)
tmp = tempfile.mkdtemp(prefix="vl3-ponte-v2-")
try:
    r = subprocess.run([os.path.join(ROOT, "reflector", "build.sh"), os.path.join(tmp, "ref")], capture_output=True, text=True)
    if r.returncode != 0:
        print("FALLITO: la patch non si applica o non compila:\n", r.stdout[-800:], r.stderr[-1500:])
        sys.exit(1)
    refl = os.path.join(tmp, "ref", "build", "vlreflector")
    cp = os.path.join(tmp, "v2")
    shutil.copytree(src, cp, ignore=shutil.ignore_patterns(".git", "build"))
    rr = subprocess.run(["make", "build/vlnode"], cwd=cp, capture_output=True, text=True)
    vlnode = os.path.join(cp, "build", "vlnode")
    cli = os.path.join(tmp, "cli")
    rc = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", os.path.join(ROOT, "firmware", "v3", "lib"), "-o", cli, os.path.join(ROOT, "firmware", "v3", "tests", "refl_client_cli.cpp")], capture_output=True, text=True)
    if rr.returncode != 0 or not os.path.exists(vlnode) or rc.returncode != 0:
        print("salto: vlnode o il client non si compilano:", rr.stderr[-300:], rc.stderr[-300:])
        sys.exit(0)
    KA, KV = "000102030405060708090a0b0c0d0e0f", "101112131415161718191a1b1c1d1e1f"
    conf = os.path.join(tmp, "clients.conf")
    open(conf, "w").write(f"12 {KA} IU5HJU/N nodoA\n13 {KV} IZ5V2/N nodoV2\n")
    tokf = os.path.join(tmp, "admin.token")
    open(tokf, "w").write("token-di-prova-0123456789\n")
    os.chmod(tokf, 0o600)
    port = random.randint(30000, 60000)
    p = subprocess.Popen([refl, "--config", conf, "--port", str(port), "--id", "1000", "--voice-mode", "4", "--duration", "40", "--web", str(port + 1), "--admin-token-file", tokf], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(0.8)
    try:
        v = subprocess.Popen([vlnode, "--id", "13", "--peer-id", "1000", "--key", KV, "--listen", "0", "--peer", f"127.0.0.1:{port}", "--duration", "14"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        time.sleep(3)
        audio = [bytes((i * 7 + k) & 255 for k in range(192)) for i in range(8)]
        frames = [vs.enc(i, audio[i], "IU5HJU", {"lat": 43.7, "lon": 11.25}, last=(i == 7)).hex() for i in range(8)]
        a = subprocess.run([cli, "--port", str(port), "--id", "12", "--key", KA, "--voice", "1", "--wait", "9"] + sum([["--send-voice", f] for f in frames], []), capture_output=True, text=True, timeout=60)
        ov = v.communicate(timeout=60)[0]
    finally:
        p.terminate()
        p.wait(timeout=10)
    lines = [l for l in ov.splitlines() if l.startswith("[pacchetto] modo 4")]
    check("collegamento ATTIVO" in ov, "il vlnode della v2 si collega al reflector C++ (collegamento v2 invariato)")
    check(len(lines) == 9, f"il vlnode riceve lo START e 8 pacchetti del modo 4, tutti validi per il codice v2 ({len(lines)})")
    check(lines and "IU5HJU" in lines[0] and all("(ripetuto)" in l for l in lines), "con il nominativo di A e RELAYED (ripetuto)")
    check(lines and int(lines[-1].split()[8], 16) & 2 and not any(int(l.split()[8], 16) & 2 for l in lines[:-1]), "solo l'ultimo pacchetto ha il flag END")
    check("firme errate 0" in ov, "nessuna firma rifiutata dal nodo v2")
    # ponte spento dal reflector (--no-voice-bridge): il vlnode non riceve niente
    port = random.randint(30000, 60000)
    p = subprocess.Popen([refl, "--config", conf, "--port", str(port), "--id", "1000", "--voice-mode", "4", "--no-voice-bridge", "--duration", "30", "--web", str(port + 1), "--admin-token-file", tokf], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(0.8)
    try:
        v = subprocess.Popen([vlnode, "--id", "13", "--peer-id", "1000", "--key", KV, "--listen", "0", "--peer", f"127.0.0.1:{port}", "--duration", "12"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        time.sleep(3)
        subprocess.run([cli, "--port", str(port), "--id", "12", "--key", KA, "--voice", "1", "--wait", "8"] + sum([["--send-voice", f] for f in frames], []), capture_output=True, text=True, timeout=60)
        ov = v.communicate(timeout=60)[0]
    finally:
        p.terminate()
        p.wait(timeout=10)
    check("collegamento ATTIVO" in ov and "[pacchetto] modo 4" not in ov, "con --no-voice-bridge il reflector non traduce: il vlnode non riceve voce V3")
finally:
    shutil.rmtree(tmp, ignore_errors=True)
print("FALLITI: %d" % fails if fails else "TUTTO OK")
sys.exit(1 if fails else 0)
