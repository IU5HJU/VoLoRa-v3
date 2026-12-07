#!/usr/bin/env python3
"""Server di sola lettura per i pacchetti di zona (mappe .mbtiles e rubriche), da far girare sul PC del reflector.

  python3 tools/server_zone.py --cartella /mnt/usb/zone --porta 8443 --cert fullchain.pem --chiave privkey.pem
  python3 tools/server_zone.py --cartella ./zone --porta 8088                  (senza TLS: SOLO per prove locali)

Serve soltanto file *.mbtiles, rubrica*.json e l'elenco /indice.json, in sola lettura (GET e HEAD); niente sottocartelle, niente elenco della cartella.
L'APK e' servito in HTTPS e non ammette contenuti misti: per il download dall'app il server DEVE avere un certificato valido (si puo' riusare quello
della pagina pubblica del reflector) e manda `Access-Control-Allow-Origin: *`. Supporta la ripresa del download (Range) e, con un segnale SIGHUP (`systemctl reload`), ricarica il certificato rinnovato senza fermarsi. Se la cartella manca
(disco USB smontato) risponde 503 senza fermarsi. Non e' fatto per reggere molti telefoni insieme: al massimo --max-scarichi trasferimenti
contemporanei (di base 3), gli altri ricevono 503 e Retry-After."""
import argparse, json, os, re, socketserver, ssl, sys, threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

OK = re.compile(r"^(?:[A-Za-z0-9][A-Za-z0-9._-]{0,80}\.mbtiles|rubrica[A-Za-z0-9._-]{0,60}\.json)$")
CHUNK = 256 * 1024


class H(BaseHTTPRequestHandler):
    server_version = "VoLoRaZone"
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *a):
        if self.server.verbose:
            sys.stderr.write("%s - %s\n" % (self.address_string(), fmt % a))

    def _send(self, code, body=b"", ctype="application/json; charset=utf-8", extra=()):
        self.send_response(code)
        self.send_header("Content-Type", ctype); self.send_header("Content-Length", str(len(body)))
        self.send_header("Access-Control-Allow-Origin", "*"); self.send_header("X-Content-Type-Options", "nosniff")
        for k, v in extra:
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD" and body:
            self.wfile.write(body)

    def _err(self, code, msg, extra=()):
        self._send(code, json.dumps({"ok": False, "error": msg}).encode(), extra=extra)

    def do_OPTIONS(self):
        self._send(204, b"", extra=(("Access-Control-Allow-Methods", "GET, HEAD, OPTIONS"), ("Access-Control-Allow-Headers", "Range")))

    def do_POST(self): self._err(405, "metodo non ammesso", (("Allow", "GET, HEAD, OPTIONS"),))
    do_PUT = do_DELETE = do_PATCH = do_POST

    def _files(self):
        d = self.server.cartella
        if not os.path.isdir(d):
            return None
        out = []
        for n in sorted(os.listdir(d)):
            p = os.path.join(d, n)
            if OK.match(n) and os.path.isfile(p):
                out.append((n, os.path.getsize(p)))
        return out

    def do_HEAD(self): self.do_GET()

    def do_GET(self):
        path = self.path.split("?", 1)[0]
        files = self._files()
        if files is None:
            return self._err(503, "la cartella dei pacchetti non e' disponibile (disco non collegato?)", (("Retry-After", "60"),))
        if path in ("/", "/indice.json"):
            return self._send(200, json.dumps({"formato": "vl-zone-1", "file": [{"nome": n, "byte": s} for n, s in files]}, ensure_ascii=False).encode(), extra=(("Cache-Control", "no-store"),))
        name = path.lstrip("/")
        if not OK.match(name) or name not in dict(files):
            return self._err(404, "non trovato")
        full = os.path.join(self.server.cartella, name); size = os.path.getsize(full)
        ctype = "application/json; charset=utf-8" if name.endswith(".json") else "application/octet-stream"
        start, end, code = 0, size - 1, 200
        rg = self.headers.get("Range")
        if rg:
            m = re.fullmatch(r"bytes=(\d*)-(\d*)", rg.strip())
            if not m or (not m.group(1) and not m.group(2)):
                return self._err(416, "intervallo non valido", (("Content-Range", "bytes */%d" % size),))
            if m.group(1):
                start = int(m.group(1)); end = int(m.group(2)) if m.group(2) else size - 1
            else:
                start = max(0, size - int(m.group(2))); end = size - 1
            end = min(end, size - 1)
            if start > end or start >= size:
                return self._err(416, "intervallo non valido", (("Content-Range", "bytes */%d" % size),))
            code = 206
        n = end - start + 1
        extra = [("Accept-Ranges", "bytes"), ("Cache-Control", "no-cache")]
        if code == 206:
            extra.append(("Content-Range", "bytes %d-%d/%d" % (start, end, size)))
        if self.command == "HEAD":
            return self._head(code, ctype, n, extra)
        if not self.server.slots.acquire(blocking=False):
            return self._err(503, "troppi scaricamenti in corso: riprova fra poco", (("Retry-After", "30"),))
        try:
            self._head(code, ctype, n, extra)
            with open(full, "rb") as f:
                f.seek(start); left = n
                while left > 0:
                    b = f.read(min(CHUNK, left))
                    if not b:
                        break
                    self.wfile.write(b); left -= len(b)
        except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
            self.close_connection = True
        finally:
            self.server.slots.release()

    def _head(self, code, ctype, n, extra):
        self.send_response(code)
        self.send_header("Content-Type", ctype); self.send_header("Content-Length", str(n))
        self.send_header("Access-Control-Allow-Origin", "*"); self.send_header("X-Content-Type-Options", "nosniff")
        for k, v in extra:
            self.send_header(k, v)
        self.end_headers()


class Srv(ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):      # un telefono che chiude la connessione non e' un errore del server
        e = sys.exc_info()[1]
        if isinstance(e, (ConnectionResetError, BrokenPipeError, ssl.SSLError, TimeoutError)):
            return
        super().handle_error(request, client_address)


def crea(cartella, porta, cert=None, chiave=None, max_scarichi=3, bind="0.0.0.0", verbose=False):
    s = Srv((bind, porta), H)
    s.cartella = os.path.abspath(cartella); s.slots = threading.Semaphore(max_scarichi); s.verbose = verbose
    s.ctx = None; s.cert, s.chiave = cert, chiave
    if cert:
        s.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); s.ctx.load_cert_chain(cert, chiave)
        s.socket = s.ctx.wrap_socket(s.socket, server_side=True)
    return s


def ricarica_certificato(s):
    """Rilegge certificato e chiave (dopo il rinnovo di Let's Encrypt): vale per i collegamenti nuovi. Se i file non sono leggibili o non sono una coppia, resta il vecchio."""
    if not s.ctx:
        return False
    try:
        nuovo = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); nuovo.load_cert_chain(s.cert, s.chiave)
        s.ctx.load_cert_chain(s.cert, s.chiave)
        return True
    except (OSError, ssl.SSLError) as e:
        print("certificato non ricaricato (resta il vecchio): %s" % e, file=sys.stderr)
        return False


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--cartella", required=True); ap.add_argument("--porta", type=int, default=8443)
    ap.add_argument("--cert"); ap.add_argument("--chiave"); ap.add_argument("--bind", default="0.0.0.0")
    ap.add_argument("--max-scarichi", type=int, default=3); ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args(argv)
    if bool(a.cert) != bool(a.chiave):
        print("servono insieme --cert e --chiave", file=sys.stderr); return 2
    if not a.cert:
        print("ATTENZIONE: senza TLS l'APK non scarichera' (contenuti misti bloccati): solo per prove locali", file=sys.stderr)
    s = crea(a.cartella, a.porta, a.cert, a.chiave, a.max_scarichi, a.bind, a.verbose)
    print("pacchetti di zona da %s su %s:%d (%s)" % (s.cartella, a.bind, a.porta, "HTTPS" if a.cert else "HTTP"), flush=True)
    if a.cert:
        import signal
        signal.signal(signal.SIGHUP, lambda *_: print("certificato ricaricato" if ricarica_certificato(s) else "certificato NON ricaricato", flush=True))
    try:
        s.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
