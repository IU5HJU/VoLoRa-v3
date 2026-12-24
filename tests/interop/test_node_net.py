"""Il nodo IN RETE (firmware/v3/src/node_net.h) contro il VERO reflector C++ della v2 con la patch V3, su socket UDP veri: due nodi con guscio e archivio, un oggetto da 20000 byte dal nodo del mittente a quello
della destinataria (attraverso il reflector), richiesta alla destinataria, consegna, avviso «consegnato» al nodo di origine e testo al mittente.   python3 tests/interop/test_node_net.py"""
import os
import random
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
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
tmp = tempfile.mkdtemp(prefix="vl3-nnet-")
try:
    cli = os.path.join(tmp, "cli")
    r = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", os.path.join(ROOT, "firmware", "v3", "lib"), "-o", cli, os.path.join(ROOT, "firmware", "v3", "tests", "node_net_cli.cpp")], capture_output=True, text=True)
    if r.returncode != 0:
        print("FALLITO: non si compila:\n", r.stderr[-2500:])
        sys.exit(1)
    rb = subprocess.run([os.path.join(ROOT, "reflector", "build.sh"), os.path.join(tmp, "ref")], capture_output=True, text=True)
    refl = os.path.join(tmp, "ref", "build", "vlreflector")
    if rb.returncode != 0 or not os.path.exists(refl):
        print("salto: il reflector C++ non si compila")
        sys.exit(0)
    KA, KB = "000102030405060708090a0b0c0d0e0f", "101112131415161718191a1b1c1d1e1f"
    conf = os.path.join(tmp, "clients.conf")
    open(conf, "w").write(f"11 {KB} IK5PWR/N nodoB\n12 {KA} IU5HJU/N nodoA\n")
    tokf = os.path.join(tmp, "admin.token")
    open(tokf, "w").write("token-di-prova-0123456789\n")
    os.chmod(tokf, 0o600)
    port = random.randint(30000, 60000)
    p = subprocess.Popen([refl, "--config", conf, "--port", str(port), "--id", "1000", "--voice-mode", "1", "--duration", "120", "--web", str(port + 1), "--admin-token-file", tokf], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(0.8)
    try:
        o = subprocess.run([cli, "--port", str(port), "--ka", KA, "--kb", KB, "--bytes", "20000"], capture_output=True, text=True, timeout=100).stdout
    finally:
        p.terminate()
        p.wait(timeout=10)
    print(o)
    check("A LINK UP" in o and "B LINK UP" in o, "i due nodi si collegano al reflector")
    check("A INOLTRO 100 per IK5PWR (20000 byte) via rete" in o, "il nodo del mittente inoltra l'oggetto via rete (il nodo e' online)")
    check("B TESTO V3 IK5PWR/N>IK5PWR IMG 20KB IU5HJU" in o, "il nodo della destinataria, ricevuto l'oggetto dalla rete, la avvisa in voce con il mittente originale")
    check("B TRASMETTE" in o and "a IK5PWR (20000 byte) contenuto IDENTICO" in o, "la destinataria accetta e il nodo trasmette dal suo archivio l'oggetto intero (20000 byte), identico a quello partito (passato dal reflector in buste da 200 byte, con CRC)")
    check("B AVVISA_CONSEGNA IU5HJU IK5PWR" in o, "il nodo di destinazione avvisa l'altro che e' consegnato")
    check("A TESTO IU5HJU: consegnato a IK5PWR" in o and "CONFERMATO si" in o, "il nodo di origine, risentito il mittente, gli manda «consegnato a IK5PWR»")
    check("NODI_A IK5PWR/N" in o and "NODI_A IU5HJU/N" not in o, "il nodo A chiede da solo la lista dei nodi al reflector e vede l'altro nodo (non se stesso)")
    check("B_STORE_COUNT 0 A_STORE_COUNT 0" in o, "e gli archivi dei due nodi sono vuoti")
finally:
    shutil.rmtree(tmp, ignore_errors=True)
print("FALLITI: %d" % fails if fails else "TUTTO OK")
sys.exit(1 if fails else 0)
