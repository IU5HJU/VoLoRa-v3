"""La presentazione del nodo V3 al reflector (refl_client.h sendNodeInfo, formato node_info.h della v2) e la voce V3 come trasmissione per la dashboard: contro il VERO vlreflector C++ con la patch V3 su socket UDP.
Il nodo (refl_client_cli) manda --info (posizione, frequenza, SSID, testo) e poi un turno di voce: sul /status.json pubblico il client ha lat/lon e v3, e durante il turno 'talking' ha il nominativo
e il nodo (stazione in TX sulla dashboard).   python3 tests/interop/test_nodo_info.py   STUDIO: PC, nessuna scheda."""
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request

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


if not shutil.which("g++") or not shutil.which("make") or not os.path.exists(os.path.join(ROOT, "third_party", "VoLoRa-v2", "tools", "vlnode.cpp")):
    print("salto: manca il compilatore o il submodule")
    sys.exit(0)
tmp = tempfile.mkdtemp(prefix="vl3-info-")
try:
    r = subprocess.run([os.path.join(ROOT, "reflector", "build.sh"), os.path.join(tmp, "ref")], capture_output=True, text=True)
    if r.returncode != 0:
        print("FALLITO: il reflector non si compila:\n", r.stderr[-1500:])
        sys.exit(1)
    refl = os.path.join(tmp, "ref", "build", "vlreflector")
    cli = os.path.join(tmp, "cli")
    rc = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", os.path.join(ROOT, "firmware", "v3", "lib"), "-o", cli, os.path.join(ROOT, "firmware", "v3", "tests", "refl_client_cli.cpp")], capture_output=True, text=True)
    if rc.returncode != 0:
        print("FALLITO: il client non si compila:\n", rc.stderr[-1500:])
        sys.exit(1)
    KA = "000102030405060708090a0b0c0d0e0f"
    conf = os.path.join(tmp, "c.conf")
    open(conf, "w").write(f"12 {KA} IU5HJU/N nodoA\n")
    tokf = os.path.join(tmp, "t")
    open(tokf, "w").write("token-di-prova-0123456789\n")
    os.chmod(tokf, 0o600)
    port = random.randint(30000, 58000)
    p = subprocess.Popen([refl, "--config", conf, "--port", str(port), "--id", "1000", "--voice-mode", "4", "--duration", "30", "--public-web", str(port + 2), "--web", str(port + 1), "--admin-token-file", tokf], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(1)
    frames = [vs.enc(i, bytes(192), "IU5HJU", {"lat": 43.7, "lon": 11.25}, last=(i == 19)).hex() for i in range(20)]
    try:
        a = subprocess.Popen([cli, "--port", str(port), "--id", "12", "--key", KA, "--voice", "1", "--info", "43.7955,10.8806,433475,11,Nodo VoLoRa V3", "--wait", "16"] + sum([["--send-voice", f] for f in frames], []), stdout=subprocess.DEVNULL)
        mid = None
        end = time.time() + 12
        got_node = None
        while time.time() < end:
            time.sleep(0.4)
            try:
                st = json.loads(urllib.request.urlopen(f"http://127.0.0.1:{port + 2}/status.json", timeout=2).read())
            except Exception:
                continue
            for c in st.get("clients", []):
                if "lat" in c and c.get("call") == "IU5HJU/N":
                    got_node = c
            if st.get("talking") and mid is None:
                mid = st["talking"]
        a.wait(timeout=20)
    finally:
        p.terminate()
        p.wait(timeout=10)
    check(got_node is not None and abs(got_node["lat"] - 43.7955) < 1e-3 and abs(got_node["lon"] - 10.8806) < 1e-3 and got_node.get("v3") is True, "il nodo V3 compare sulla mappa con la sua posizione (presentazione) e v3: true")
    check(got_node is not None and got_node.get("freqKhz") == 433475, "la mappa ha anche la frequenza del nodo (freqKhz 433475): chi la cambia per un disturbo si vede")
    check(mid is not None and mid.get("callsign") == "IU5HJU", "durante il turno di voce V3 la dashboard ha la stazione in TX (nominativo IU5HJU)")
    check(mid is not None and mid.get("distanceKm") is not None, "e la distanza dal nodo (la stazione ha la posizione e il nodo si e' presentato)")
finally:
    shutil.rmtree(tmp, ignore_errors=True)
print("FALLITI: %d" % fails if fails else "TUTTO OK")
sys.exit(1 if fails else 0)
