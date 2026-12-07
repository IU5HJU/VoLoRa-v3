"""Server dei pacchetti di zona (tools/server_zone.py): sola lettura, solo i file ammessi, CORS, ripresa, disco assente, HTTPS.   python3 tests/sim/test_server_zone.py"""
import http.client, json, os, shutil, ssl, subprocess, sys, tempfile, threading, time
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import server_zone as sz
fails = 0
def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    fails += 0 if c else 1

def req(port, method, path, hdrs=None, tls=False):
    c = (http.client.HTTPSConnection("127.0.0.1", port, context=ssl._create_unverified_context(), timeout=10) if tls else http.client.HTTPConnection("127.0.0.1", port, timeout=10))
    c.request(method, path, headers=hdrs or {}); r = c.getresponse(); b = r.read(); h = dict((k.lower(), v) for k, v in r.getheaders()); c.close()
    return r.status, h, b

with tempfile.TemporaryDirectory() as d:
    zona = os.path.join(d, "zone"); os.makedirs(zona)
    dati = bytes(range(256)) * 4000                                  # circa 1 MB
    open(os.path.join(zona, "toscana.mbtiles"), "wb").write(dati)
    open(os.path.join(zona, "rubrica-toscana.json"), "w").write('{"formato":"vl-rubrica-1","nodi":[]}')
    open(os.path.join(zona, "segreto.txt"), "w").write("no"); open(os.path.join(zona, ".env"), "w").write("no")
    open(os.path.join(zona, "grande.mbtiles"), "wb").write(b"\0" * (48 * 1024 * 1024))   # piu' grande dei buffer: il server resta bloccato finche' il telefono non legge
    os.makedirs(os.path.join(zona, "sotto")); open(os.path.join(zona, "sotto", "x.mbtiles"), "w").write("no")
    s = sz.crea(zona, 0, bind="127.0.0.1", max_scarichi=2); port = s.server_address[1]
    threading.Thread(target=s.serve_forever, daemon=True).start()
    st, h, b = req(port, "GET", "/indice.json"); idx = json.loads(b)
    check(st == 200 and sorted(f["nome"] for f in idx["file"]) == ["grande.mbtiles", "rubrica-toscana.json", "toscana.mbtiles"], "l'indice elenca solo i file ammessi: " + str([f["nome"] for f in idx["file"]]))
    check(h.get("access-control-allow-origin") == "*", "CORS: l'app (altra origine) puo' leggere")
    st, h, b = req(port, "GET", "/toscana.mbtiles")
    check(st == 200 and b == dati and h["content-length"] == str(len(dati)), "download completo identico al file")
    st, h, b = req(port, "GET", "/toscana.mbtiles", {"Range": "bytes=1000-1999"})
    check(st == 206 and b == dati[1000:2000] and h["content-range"] == "bytes 1000-1999/%d" % len(dati), "ripresa del download (Range)")
    st, h, b = req(port, "GET", "/toscana.mbtiles", {"Range": "bytes=-100"})
    check(st == 206 and b == dati[-100:], "Range sugli ultimi byte")
    check(req(port, "GET", "/toscana.mbtiles", {"Range": "bytes=99999999-"})[0] == 416, "Range fuori dal file: 416")
    st, h, b = req(port, "HEAD", "/toscana.mbtiles")
    check(st == 200 and b == b"" and h["content-length"] == str(len(dati)), "HEAD: peso senza corpo")
    for p in ("/segreto.txt", "/.env", "/sotto/x.mbtiles", "/../etc/passwd", "/%2e%2e/etc/passwd", "/toscana.mbtiles/../segreto.txt", "/inesistente.mbtiles"):
        check(req(port, "GET", p)[0] == 404, "non servito: " + p)
    check(req(port, "POST", "/toscana.mbtiles")[0] == 405 and req(port, "DELETE", "/toscana.mbtiles")[0] == 405, "sola lettura: POST e DELETE rifiutati")
    check(req(port, "OPTIONS", "/toscana.mbtiles")[0] == 204, "OPTIONS per il controllo preliminare del browser")
    # limite di scaricamenti contemporanei: due lenti occupano i due posti, il terzo riceve 503
    lenti = []
    for _ in range(2):
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=10); c.request("GET", "/grande.mbtiles"); r = c.getresponse(); r.read(10); lenti.append(c)
    time.sleep(0.2)
    st, h, b = req(port, "GET", "/toscana.mbtiles")
    check(st == 503 and h.get("retry-after") == "30", "con due scaricamenti lenti in corso (limite 2) il terzo riceve 503 con Retry-After")
    for c in lenti: c.close()
    time.sleep(0.5)
    check(req(port, "GET", "/toscana.mbtiles")[0] == 200, "chiusi i due, i posti si liberano")
    # disco assente (cartella sparita): 503 e il server continua
    shutil.move(zona, zona + "_via")
    st, h, b = req(port, "GET", "/indice.json")
    check(st == 503 and h.get("retry-after") == "60", "cartella assente (disco USB smontato): 503 con Retry-After")
    shutil.move(zona + "_via", zona)
    check(req(port, "GET", "/indice.json")[0] == 200, "tornata la cartella, il server riprende da solo")
    s.shutdown()
    # HTTPS con un certificato di prova
    if shutil.which("openssl"):
        cert, key = os.path.join(d, "c.pem"), os.path.join(d, "k.pem")
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", cert, "-days", "1", "-subj", "/CN=localhost"], capture_output=True, check=True)
        s2 = sz.crea(zona, 0, cert, key, bind="127.0.0.1"); threading.Thread(target=s2.serve_forever, daemon=True).start()
        st, h, b = req(s2.server_address[1], "GET", "/toscana.mbtiles", tls=True)
        check(st == 200 and b == dati, "HTTPS: il pacchetto arriva intero")
        # rinnovo del certificato: nuovi file al posto dei vecchi, ricarica, il collegamento successivo vede quello nuovo; una coppia sbagliata non rompe nulla
        def impronta(): return ssl.get_server_certificate(("127.0.0.1", s2.server_address[1]))
        pem1 = impronta()
        cert2, key2 = os.path.join(d, "c2.pem"), os.path.join(d, "k2.pem")
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key2, "-out", cert2, "-days", "1", "-subj", "/CN=rinnovato"], capture_output=True, check=True)
        shutil.copy(cert2, cert); shutil.copy(key2, key)
        check(sz.ricarica_certificato(s2) and impronta() != pem1, "rinnovo: dopo la ricarica i collegamenti nuovi usano il certificato nuovo")
        shutil.copy(cert, os.path.join(d, "buono.pem")); open(key, "w").write("rotta")
        pem2 = impronta()
        check(not sz.ricarica_certificato(s2) and impronta() == pem2 and req(s2.server_address[1], "GET", "/toscana.mbtiles", tls=True)[0] == 200, "una chiave rotta non ferma il server: resta il certificato di prima")
        s2.shutdown()
    else:
        print("salto: manca openssl per la prova HTTPS")
print(f"{fails} prove fallite" if fails else "server dei pacchetti di zona: tutte le prove passate")
sys.exit(1 if fails else 0)
