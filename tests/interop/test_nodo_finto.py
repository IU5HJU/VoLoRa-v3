"""Il NODO FINTO per il PC (firmware/v3/tests/nodo_finto_cli.cpp) contro il VERO reflector C++ della v2 con la patch V3, su socket UDP veri: due nodi finti, uno che manda e uno che riceve, con tre oggetti
(un testo, un file piccolo, un'immagine): ognuno deve arrivare identico, la destinataria risponde SI da sola e il nodo di origine dice «consegnato». E' la stessa strada che fa un nodo vero (la T3) verso un altro nodo.
python3 tests/interop/test_nodo_finto.py"""
import binascii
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
tmp = tempfile.mkdtemp(prefix="vl3-finto-")
try:
    cli = os.path.join(tmp, "nodo_finto")
    r = subprocess.run(["g++", "-std=c++17", "-O1", "-I", os.path.join(ROOT, "firmware", "v3", "lib"), "-o", cli, os.path.join(ROOT, "firmware", "v3", "tests", "nodo_finto_cli.cpp")], capture_output=True, text=True)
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
    p = subprocess.Popen([refl, "--config", conf, "--port", str(port), "--id", "1000", "--voice-mode", "1", "--duration", "300", "--web", str(port + 1), "--admin-token-file", tokf], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(0.8)
    rnd = random.Random(7)
    oggetti = [("testo", 0, b"Ciao Marco, ci vediamo alle 18 al ripetitore. 73 de IU5HJU"), ("file piccolo", 1, bytes(rnd.getrandbits(8) for _ in range(900))), ("immagine", 2, bytes(rnd.getrandbits(8) for _ in range(20000)))]
    try:
        for nome, kind, dati in oggetti:
            out = os.path.join(tmp, "out-" + nome.split()[0])
            os.makedirs(out)
            f = os.path.join(tmp, "in-" + nome.split()[0])
            open(f, "wb").write(dati)
            b = subprocess.Popen([cli, "--host", "127.0.0.1", "--port", str(port), "--id", "11", "--key", KB, "--call", "IK5PWR/N", "--hear", "IK5PWR", "--yes", "--out", out, "--seconds", "70"], stdout=subprocess.PIPE, text=True)
            a = subprocess.Popen([cli, "--host", "127.0.0.1", "--port", str(port), "--id", "12", "--key", KA, "--call", "IU5HJU/N", "--hear", "IU5HJU", "--send", f, "--from", "IU5HJU", "--to", "IK5PWR", "--kind", str(kind), "--seconds", "70"], stdout=subprocess.PIPE, text=True)
            oa = a.communicate(timeout=120)[0]
            ob = b.communicate(timeout=120)[0]
            print("--- " + nome + " ---\n" + oa + ob)
            files = os.listdir(out)
            ricevuto = open(os.path.join(out, files[0]), "rb").read() if files else None
            check(ricevuto == dati, "%s (%d byte): arriva identico al secondo nodo attraverso il reflector" % (nome, len(dati)))
            check("risponde SI" in ob, "%s: la destinataria risponde SI alla richiesta del nodo" % nome)
            check("consegnato a IK5PWR" in oa, "%s: il nodo di origine, risentito il mittente, dice «consegnato a IK5PWR»" % nome)
            check("[rete] inoltro riuscito" in oa and "[rete] ricevuto da" in ob, "%s: il diario della rete racconta l'inoltro e la ricezione" % nome)
    finally:
        p.terminate()
        p.wait(timeout=10)
finally:
    shutil.rmtree(tmp, ignore_errors=True)
print("FALLITI: %d" % fails if fails else "TUTTO OK")
sys.exit(1 if fails else 0)
