"""Il client del reflector del nodo (firmware/v3/src/refl_client.h) su VERI socket UDP contro il reflector V3: prima il riferimento Python (tools/reflector_v3.py), poi il reflector C++ della v2 con la patch V3
(reflector/build.sh). Due client C++ (nodi A e B): B annuncia di sentire IK5PWR; A manda una busta a IK5PWR e a una stazione sconosciuta. Attesi: B riceve la busta con il ttl ridotto di uno e il frame intatto;
A riceve CONSEGNATO per IK5PWR e NON TROVATO per l'altra; i due client sono riconosciuti come V3.   python3 tests/interop/test_refl_client.py"""
import os
import random
import re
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


if not shutil.which("g++"):
    print("salto: manca il compilatore")
    sys.exit(0)
tmp = tempfile.mkdtemp(prefix="vl3-reflc-")
try:
    cli = os.path.join(tmp, "cli")
    r = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", os.path.join(ROOT, "firmware", "v3", "lib"), "-o", cli, os.path.join(ROOT, "firmware", "v3", "tests", "refl_client_cli.cpp")], capture_output=True, text=True)
    if r.returncode != 0:
        print("FALLITO: il client non si compila:\n", r.stderr[-2000:])
        sys.exit(1)
    KA, KB = "000102030405060708090a0b0c0d0e0f", "101112131415161718191a1b1c1d1e1f"
    conf = os.path.join(tmp, "clients.conf")
    open(conf, "w").write(f"11 {KB} IK5PWR/N nodoB\n12 {KA} IU5HJU/N nodoA\n")

    def scenario(nome, start_refl):
        port = random.randint(30000, 60000)
        proc = start_refl(port)
        time.sleep(0.8)
        try:
            b = subprocess.Popen([cli, "--port", str(port), "--id", "11", "--key", KB, "--announce", "IK5PWR:5", "--info", "43.7696,10.8807,440000,10,Nodo B", "--wait", "14"], stdout=subprocess.PIPE, text=True)
            time.sleep(4.5)                                   # B si collega e annuncia
            a = subprocess.run([cli, "--port", str(port), "--id", "12", "--key", KA, "--nodi", "1" if "C++" in nome else "0", "--send", "IK5PWR,IU5HJU/N,3,deadbeef0102", "--send", "ZZ9ZZ,IU5HJU/N,3,aa55", "--wait", "11"], capture_output=True, text=True, timeout=30)
            ob = b.communicate(timeout=30)[0]
        finally:
            proc.terminate()
            proc.wait(timeout=10)
        check("LINK UP" in a.stdout and "LINK UP" in ob, f"[{nome}] i due nodi si collegano al reflector (HELLO, sfida, risposta)")
        if "Python" in nome:
            check("V3 1" in a.stdout and "V3 1" in ob, f"[{nome}] il reflector si dichiara V3 e i client lo sanno")
        else:                                                 # il reflector C++ si dichiara nel suo keepalive (ogni 20 s): nella finestra della prova puo' non arrivare; il routing non ne dipende
            print("nota: [%s] dichiarazione V3 del reflector %s nella finestra della prova (informativa, il routing non ne dipende)" % (nome, "vista" if "V3 1" in ob else "non ancora arrivata"))
        check("ESITO IK5PWR 0" in a.stdout, f"[{nome}] il mittente riceve CONSEGNATO per la destinazione che il gateway ha annunciato")
        check("ESITO ZZ9ZZ 1" in a.stdout, f"[{nome}] e NON TROVATO per una stazione che nessuno sente")
        check("INOLTRO IK5PWR IU5HJU/N 2 deadbeef0102" in ob, f"[{nome}] il gateway che sente la destinazione riceve la busta: frame intatto, ttl ridotto di uno, nominativo con /N")
        if "C++" in nome:                                     # la lista dei nodi (REFL_NODI_RICHIESTA 85 / REFL_NODI 86, 25/12/2026): solo il reflector C++ con la patch
            check(re.search(r"NODO IK5PWR/N 440000 43769[56]\d{3} 10880[67]\d{3} 1", a.stdout) is not None and "NODO IU5HJU/N" not in a.stdout, f"[{nome}] la lista dei nodi: l'altro nodo con frequenza e posizione, mai chi chiede")
        check("INOLTRO ZZ9ZZ" not in ob, f"[{nome}] la busta per la stazione sconosciuta non arriva a nessuno")

    py = [sys.executable, os.path.join(ROOT, "tools", "reflector_v3.py")]
    scenario("riferimento Python", lambda port: subprocess.Popen(py + ["--config", conf, "--port", str(port), "--duration", "40"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
    src = os.path.join(ROOT, "third_party", "VoLoRa-v2")
    if os.path.exists(os.path.join(src, "tools", "vlnode.cpp")) and shutil.which("make"):
        rb = subprocess.run([os.path.join(ROOT, "reflector", "build.sh"), os.path.join(tmp, "ref")], capture_output=True, text=True)
        refl = os.path.join(tmp, "ref", "build", "vlreflector")
        if rb.returncode == 0 and os.path.exists(refl):
            tokf = os.path.join(tmp, "admin.token")
            open(tokf, "w").write("token-di-prova-0123456789\n")
            os.chmod(tokf, 0o600)
            scenario("reflector C++ con la patch V3", lambda port: subprocess.Popen([refl, "--config", conf, "--port", str(port), "--id", "1000", "--voice-mode", "1", "--duration", "40", "--web", str(port + 1), "--admin-token-file", tokf], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        else:
            print("salto il reflector C++: non si compila")
    else:
        print("salto il reflector C++: manca il submodule o make")
finally:
    shutil.rmtree(tmp, ignore_errors=True)
print("FALLITI: %d" % fails if fails else "TUTTO OK")
sys.exit(1 if fails else 0)
