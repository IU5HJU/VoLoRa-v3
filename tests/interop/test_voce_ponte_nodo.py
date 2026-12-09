"""Il ponte della voce con il client del nodo VERO (firmware/v3/src/refl_client.h, capacita' VOCE) e il reflector su VERI socket UDP: prima il riferimento Python, poi il reflector C++ con la patch V3 (modo voce 4).
Due nodi V3 (programma refl_client_cli, A che manda e B che ascolta) e un client v2 finto (tools/nodelink.py, collegamento v2 invariato). Attesi: la voce V3 di A arriva a B (RELAYED, audio uguale) e
al client v2 tradotta (START + un pacchetto per frame); un turno v2 arriva a B come frame V3.    python3 tests/interop/test_voce_ponte_nodo.py
STUDIO: tutto sul PC, nessuna scheda."""
import os
import random
import shutil
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import nodelink as nl  # noqa: E402
import voce_ponte as vp  # noqa: E402
import voce_standard as vs  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


def audio(i):
    return bytes((i * 7 + k) & 255 for k in range(192))


if not shutil.which("g++"):
    print("salto: manca il compilatore")
    sys.exit(0)
tmp = tempfile.mkdtemp(prefix="vl3-ponte-")
try:
    cli = os.path.join(tmp, "cli")
    r = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", os.path.join(ROOT, "firmware", "v3", "lib"), "-o", cli, os.path.join(ROOT, "firmware", "v3", "tests", "refl_client_cli.cpp")], capture_output=True, text=True)
    if r.returncode != 0:
        print("FALLITO: il client non si compila:\n", r.stderr[-2000:])
        sys.exit(1)
    KA, KB, KC = "000102030405060708090a0b0c0d0e0f", "101112131415161718191a1b1c1d1e1f", "202122232425262728292a2b2c2d2e2f"
    conf = os.path.join(tmp, "clients.conf")
    open(conf, "w").write(f"11 {KB} IK5PWR/N nodoB\n12 {KA} IU5HJU/N nodoA\n13 {KC} IZ5V2/N nodoV2\n")
    calls = ["IU5HJU"]
    frames = [vs.enc(i, audio(i), "IU5HJU", {"loc": "JN53ab"}, last=(i == 7)).hex() for i in range(8)]

    def scenario(nome, start_refl):
        port = random.randint(30000, 60000)
        proc = start_refl(port)
        time.sleep(0.8)
        try:
            rng = random.Random(5)
            sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            sock.settimeout(0.05)
            dst = ("127.0.0.1", port)
            link = nl.NodeLink(13, 1000, bytes.fromhex(KC), 77, lambda: rng.getrandbits(32))
            got = []
            t0 = time.monotonic()

            def pump(secs):
                end = time.monotonic() + secs
                while time.monotonic() < end:
                    now = int((time.monotonic() - t0) * 1000)
                    m = link.maintenance(now)
                    if m:
                        sock.sendto(m, dst)
                    try:
                        d, _ = sock.recvfrom(2048)
                    except socket.timeout:
                        continue
                    rx = link.on_datagram(d, now)
                    for rep in rx.replies:
                        sock.sendto(rep, dst)
                    if rx.kind == nl.PACKET_OK:
                        got.append(rx.packet)

            b = subprocess.Popen([cli, "--port", str(port), "--id", "11", "--key", KB, "--voice", "1", "--wait", "26"], stdout=subprocess.PIPE, text=True)
            pump(5.0)                                                # il client v2 e B si collegano
            check(link.link_up(int((time.monotonic() - t0) * 1000)), f"[{nome}] il client v2 finto si collega (collegamento v2 invariato)")
            a = subprocess.Popen([cli, "--port", str(port), "--id", "12", "--key", KA, "--voice", "1", "--wait", "9"] + sum([["--send-voice", f] for f in frames], []), stdout=subprocess.PIPE, text=True)
            pump(9.0)
            oa = a.communicate(timeout=30)[0]
            v2 = [p for p in got if (p[0] >> 4) == 2 and (p[0] & 15) == 4]
            pp = [vp.parse_v2_voice(p) for p in v2]
            check(len(v2) == 9 and all(x is not None for x in pp), f"[{nome}] il client v2 riceve da A lo START e 8 pacchetti di audio tradotti ({len(v2)})")
            check(pp and pp[0]["call"] == "IU5HJU" and [x["audio"] for x in pp[1:]] == [audio(i) for i in range(8)] and pp[-1]["flags"] & vp.FLAG_END and all(p[4] & 0x80 for p in v2), f"[{nome}] nominativo, audio identico byte per byte, END e RELAYED")
            # il client v2 parla: B deve ricevere frame V3
            pos7 = vp.pos_v3_to_v2({"lat": 43.7, "lon": 11.25})
            turn = [vp.enc_v2_voice(0x0C0C, 0, vp.FLAG_START | vp.FLAG_CALLSIGN | vp.FLAG_POSITION, call="IZ5V2", pos=pos7)]
            turn += [vp.enc_v2_voice(0x0C0C, i + 1, vp.FLAG_END if i == 5 else 0, audio(50 + i)) for i in range(6)]
            now = int((time.monotonic() - t0) * 1000)
            for p in turn:
                sock.sendto(link.make_packet(p), dst)
                pump(0.12)
            pump(1.0)
            ob = b.communicate(timeout=40)[0]
        finally:
            proc.terminate()
            proc.wait(timeout=10)
        voce = [bytes.fromhex(l.split()[1]) for l in ob.splitlines() if l.startswith("VOCE ")]
        dec = [vs.dec(f) for f in voce]
        check(sum(1 for d in dec if d and d["payload"] in [audio(i) for i in range(8)]) == 8, f"[{nome}] B (nodo V3) riceve da A gli 8 frame V3 con l'audio uguale")
        check(all(d["relayed"] for d in dec if d), f"[{nome}] tutti i frame dati al nodo sono RELAYED: nessun altro nodo li rimanda su")
        dv2 = [d for d in dec if d and d["payload"] in [audio(50 + i) for i in range(6)]]
        so = [d for d in dec if d and d["start"] and d["payload"] == b"" and d["call"] == "IZ5V2"]
        check(len(dv2) == 6 and len(so) == 1 and dv2[-1]["last"] and dv2[-1]["call"] == "IZ5V2", f"[{nome}] B riceve il turno del client v2 tradotto: START piccolo senza audio con il nominativo IZ5V2, 6 frame V3 con l'audio, ultimo (con il nominativo)")

    py = [sys.executable, os.path.join(ROOT, "tools", "reflector_v3.py")]
    scenario("riferimento Python", lambda port: subprocess.Popen(py + ["--config", conf, "--port", str(port), "--voice-mode", "4", "--duration", "60"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
    src = os.path.join(ROOT, "third_party", "VoLoRa-v2")
    if os.path.exists(os.path.join(src, "tools", "vlnode.cpp")) and shutil.which("make"):
        rb = subprocess.run([os.path.join(ROOT, "reflector", "build.sh"), os.path.join(tmp, "ref")], capture_output=True, text=True)
        refl = os.path.join(tmp, "ref", "build", "vlreflector")
        if rb.returncode == 0 and os.path.exists(refl):
            tokf = os.path.join(tmp, "admin.token")
            open(tokf, "w").write("token-di-prova-0123456789\n")
            os.chmod(tokf, 0o600)
            scenario("reflector C++ con la patch V3", lambda port: subprocess.Popen([refl, "--config", conf, "--port", str(port), "--id", "1000", "--voice-mode", "4", "--duration", "60", "--web", str(port + 1), "--admin-token-file", tokf], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        else:
            print("salto il reflector C++: non si compila")
    else:
        print("salto il reflector C++: manca il submodule o make")
finally:
    shutil.rmtree(tmp, ignore_errors=True)
print("FALLITI: %d" % fails if fails else "TUTTO OK")
sys.exit(1 if fails else 0)
