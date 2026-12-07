"""Pacchetti di zona dal reflector C++ (reflector/zone.patch, zone_files.h): /zone/indice.json e /zone/NOME.mbtiles sulla porta pubblica in HTTPS.
Prova col reflector vero: elenco, file intero, ripresa (Range), file non ammessi, cartella assente, e soprattutto che il ciclo principale non si fermi
mentre dei download sono bloccati (la pagina pubblica risponde subito) e che oltre 2 scaricamenti insieme arrivi un 503.
Salta se manca il compilatore, il submodule o openssl.   python3 tests/interop/test_zone_reflector.py [cartella-gia'-compilata-con-build.sh]"""
import http.client
import json
import os
import shutil
import socket
import ssl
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
if not shutil.which("openssl") or not shutil.which("g++") or not os.path.exists(os.path.join(src, "tools", "vlnode.cpp")):
    print("salto: manca openssl, il compilatore o il submodule della v2")
    sys.exit(0)
tmp = tempfile.mkdtemp(prefix="vl3-zone-")
proc = None
try:
    if len(sys.argv) > 1:
        refl = os.path.join(sys.argv[1], "build", "vlreflector")
    else:
        r = subprocess.run([os.path.join(ROOT, "reflector", "build.sh"), os.path.join(tmp, "ref")], capture_output=True, text=True)
        if r.returncode != 0:
            print("FALLITO: la patch non si applica o non compila:\n", r.stdout[-800:], r.stderr[-1500:])
            sys.exit(1)
        refl = os.path.join(tmp, "ref", "build", "vlreflector")
    zd = os.path.join(tmp, "zone")
    os.makedirs(zd)
    os.makedirs(os.path.join(zd, "sub.mbtiles"))              # una cartella con nome da file: non e' un file
    big = os.urandom(1000) * 40000                            # 40 MB: riempie i buffer dei socket
    open(os.path.join(zd, "toscana.mbtiles"), "wb").write(big)
    piccolo = os.urandom(5000)
    open(os.path.join(zd, "piccolo.mbtiles"), "wb").write(piccolo)
    open(os.path.join(zd, "rubrica-toscana.json"), "w").write('{"formato":"vl-rubrica-1","nodi":[]}')
    open(os.path.join(zd, "segreto.txt"), "w").write("non si scarica")
    open(os.path.join(tmp, "fuori.mbtiles"), "wb").write(b"fuori dalla cartella")
    cert, key = os.path.join(tmp, "c.pem"), os.path.join(tmp, "c.key")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", cert, "-days", "1", "-subj", "/CN=localhost"], capture_output=True, check=True)
    keys = {2: "000102030405060708090a0b0c0d0e0f"}
    conf = os.path.join(tmp, "ref.conf")
    open(conf, "w").write("".join(f"{i} {k} nodo{i}\n" for i, k in keys.items()))
    tokf = os.path.join(tmp, "admin.token")
    open(tokf, "w").write("token-di-prova-0123456789\n")
    os.chmod(tokf, 0o600)
    s = socket.socket(); s.bind(("127.0.0.1", 0)); base = s.getsockname()[1]; s.close()
    port, web, pub = base, base + 1, base + 2
    proc = subprocess.Popen([refl, "--config", conf, "--port", str(port), "--id", "1000", "--voice-mode", "1", "--duration", "120", "--web", str(web), "--admin-token-file", tokf,
                             "--public-web", str(pub), "--public-bind", "127.0.0.1", "--public-tls-cert", cert, "--public-tls-key", key, "--zone-dir", zd],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    ctx = ssl.create_default_context(); ctx.check_hostname = False; ctx.verify_mode = ssl.CERT_NONE
    for _ in range(50):
        try:
            socket.create_connection(("127.0.0.1", pub), 0.3).close(); break
        except OSError:
            time.sleep(0.1)

    def get(path, method="GET", hdr=None, timeout=20):
        c = http.client.HTTPSConnection("127.0.0.1", pub, timeout=timeout, context=ctx)
        c.request(method, path, headers=hdr or {})
        r = c.getresponse(); body = r.read(); h = dict((k.lower(), v) for k, v in r.getheaders()); c.close()
        return r.status, h, body

    st, h, b = get("/")
    check(st == 200 and b'href="mappa"' in b and b'mapbtn' in b and b'id="listenlink" href="ascolto"' in b, "la pagina principale ha i pulsanti della mappa e dell'ascolto dal web")
    st, h, b = get("/zone/indice.json")
    idx = json.loads(b)
    nomi = {f["nome"]: f["byte"] for f in idx["file"]}
    check(st == 200 and idx["formato"] == "vl-zone-1" and nomi == {"toscana.mbtiles": len(big), "piccolo.mbtiles": 5000, "rubrica-toscana.json": 36}, "l'elenco ha solo i file ammessi (non segreto.txt, non la cartella): %s" % nomi)
    check(h.get("access-control-allow-origin") == "*", "CORS aperto (l'app e il file hanno origini diverse)")
    st, h, b = get("/zone/piccolo.mbtiles")
    check(st == 200 and b == piccolo and h.get("content-length") == "5000", "il file piccolo arriva intero e identico, in HTTPS")
    t0 = time.time(); st, h, b = get("/zone/toscana.mbtiles", timeout=60)
    check(st == 200 and b == big, "il file da 40 MB arriva intero e identico (%.1f s)" % (time.time() - t0))
    st, h, b = get("/zone/toscana.mbtiles", hdr={"Range": "bytes=1000-1999"})
    check(st == 206 and b == big[1000:2000] and h.get("content-range") == "bytes 1000-1999/%d" % len(big), "Range: 206 e solo i byte chiesti")
    st, h, b = get("/zone/toscana.mbtiles", hdr={"Range": "bytes=%d-" % (len(big) - 100)})
    check(st == 206 and b == big[-100:], "Range aperto: riprende fino alla fine")
    st, h, b = get("/zone/toscana.mbtiles", hdr={"Range": "bytes=-50"})
    check(st == 206 and b == big[-50:], "Range sugli ultimi byte")
    st, h, b = get("/zone/toscana.mbtiles", hdr={"Range": "bytes=%d-" % (len(big) + 5)})
    check(st == 416, "Range oltre la fine: 416")
    st, h, b = get("/zone/toscana.mbtiles", method="HEAD")
    check(st == 200 and h.get("content-length") == str(len(big)) and b == b"", "HEAD: dimensione senza corpo")
    st, h, b = get("/zone/rubrica-toscana.json")
    check(st == 200 and h.get("content-type", "").startswith("application/json") and b"vl-rubrica-1" in b, "la rubrica si scarica come JSON")
    for p in ["/zone/segreto.txt", "/zone/sub.mbtiles", "/zone/../fuori.mbtiles", "/zone/%2e%2e/fuori.mbtiles", "/zone/..%2ffuori.mbtiles", "/zone/ref.conf", "/zone/", "/zone/nonesiste.mbtiles"]:
        st, h, b = get(p)
        check(st in (404, 400) and b"fuori dalla cartella" not in b and b"non si scarica" not in b, "non ammesso: %s -> %d" % (p, st))
    st, h, b = get("/zone/piccolo.mbtiles", method="POST")
    check(st in (405, 404, 400), "solo lettura: POST rifiutato (%d)" % st)

    # download bloccati: nessuno legge, il reflector non deve fermarsi e oltre 2 insieme deve dire 503
    lenti = []
    for _ in range(2):
        so = socket.create_connection(("127.0.0.1", pub)); so.settimeout(10)
        w = ctx.wrap_socket(so, server_hostname="localhost")
        w.sendall(b"GET /zone/toscana.mbtiles HTTP/1.1\r\nHost: x\r\n\r\n")
        lenti.append(w)
    time.sleep(1.0)
    t0 = time.time(); st, h, b = get("/", timeout=5)
    check(st == 200 and time.time() - t0 < 3, "con 2 scaricamenti fermi la pagina pubblica risponde subito (%.2f s): il ciclo principale non si blocca" % (time.time() - t0))
    st, h, b = get("/zone/piccolo.mbtiles")
    check(st == 503 and "retry-after" in h, "il terzo scaricamento insieme: 503 con Retry-After")
    for w in lenti:
        w.close()
    time.sleep(12)   # il thread si accorge del client sparito (tempo massimo di scrittura 10 s)
    st, h, b = get("/zone/piccolo.mbtiles")
    check(st == 200 and b == piccolo, "chiusi i download fermi, i posti si liberano")
    proc.terminate(); proc.wait(5)

    # cartella assente (disco USB scollegato): 503 pulito, e il reflector va avanti
    shutil.move(zd, zd + ".staccata")
    proc = subprocess.Popen([refl, "--config", conf, "--port", str(port + 10), "--id", "1000", "--voice-mode", "1", "--duration", "30", "--web", str(web + 10), "--admin-token-file", tokf,
                             "--public-web", str(pub), "--public-bind", "127.0.0.1", "--public-tls-cert", cert, "--public-tls-key", key, "--zone-dir", zd], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    time.sleep(1.5)
    st, h, b = get("/zone/indice.json")
    check(st == 503 and h.get("retry-after") == "60", "disco scollegato: 503 con Retry-After")
    st, h, b = get("/")
    check(st == 200, "e la pagina pubblica va avanti")
    proc.terminate(); proc.wait(5)
    # senza --zone-dir il servizio non c'e'
    proc = subprocess.Popen([refl, "--config", conf, "--port", str(port + 20), "--id", "1000", "--voice-mode", "1", "--duration", "30", "--web", str(web + 20), "--admin-token-file", tokf,
                             "--public-web", str(pub), "--public-bind", "127.0.0.1", "--public-tls-cert", cert, "--public-tls-key", key], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    time.sleep(1.5)
    st, h, b = get("/zone/indice.json")
    check(st == 404, "senza --zone-dir: /zone/ non esiste (%d)" % st)
    proc.terminate(); proc.wait(5)
    proc = None
finally:
    if proc and proc.poll() is None:
        proc.kill()
    shutil.rmtree(tmp, ignore_errors=True)
print("pacchetti di zona dal reflector: " + ("FALLITE %d prove" % fails if fails else "tutte le prove passate"))
sys.exit(1 if fails else 0)
