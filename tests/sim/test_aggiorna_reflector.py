"""Prove di reflector/aggiorna-reflector-v3.sh (aggiornamento del reflector con un solo comando) con un systemctl finto e una cartella di prova:
aggiornamento riuscito, impronta sbagliata, programma senza HTTPS, gia' aggiornato, servizio che non riparte (ritorno automatico), ripristino,
ripristino della V2, prova a secco, scaricamento da un indirizzo locale.   python3 tests/sim/test_aggiorna_reflector.py"""
import hashlib
import http.server
import os
import shutil
import subprocess
import sys
import tempfile
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
SCRIPT = os.path.join(ROOT, "reflector", "aggiorna-reflector-v3.sh")
fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


def prog(tag, tls=True, bad=False):
    return "#!/bin/sh\n# %s%s\n%s\n" % (tag, " BAD" if bad else "", 'echo "TLS: si"' if tls else 'echo "TLS: no"')


def sha(b):
    return hashlib.sha256(b.encode()).hexdigest()


tmp = tempfile.mkdtemp(prefix="vlagg-")
try:
    stub = os.path.join(tmp, "stub"); os.makedirs(stub)
    d = os.path.join(tmp, "opt"); os.makedirs(d)
    log, state = os.path.join(tmp, "log"), os.path.join(tmp, "state")
    open(os.path.join(stub, "systemctl"), "w").write(f"""#!/bin/sh
echo "$@" >> {log}
case "$1" in
  stop) echo inactive > {state} ;;
  start) if grep -q BAD "{d}/vlreflector"; then echo failed > {state}; else echo active > {state}; fi ;;
  is-active) cat {state}; [ "$(cat {state})" = active ] ;;
esac
""")
    open(os.path.join(stub, "journalctl"), "w").write("#!/bin/sh\necho riga-di-registro\n")
    for n in ("systemctl", "journalctl"):
        os.chmod(os.path.join(stub, n), 0o755)
    env = dict(os.environ, PATH=stub + ":" + os.environ["PATH"], VL_DIR=d, VL_ATTESA="0", VL_SUDO="", TMPDIR=tmp)

    def run(*a, extra=None):
        e = dict(env); e.update(extra or {})
        return subprocess.run([SCRIPT, *a], capture_output=True, text=True, env=e, timeout=60)

    def rd(p):
        return open(os.path.join(d, p)).read() if os.path.exists(os.path.join(d, p)) else None

    def reset():
        for f in os.listdir(d):
            os.remove(os.path.join(d, f))
        open(os.path.join(d, "vlreflector"), "w").write(VECCHIO); os.chmod(os.path.join(d, "vlreflector"), 0o755)
        open(os.path.join(d, "vlreflector.v2-standard"), "w").write(V2); os.chmod(os.path.join(d, "vlreflector.v2-standard"), 0o755)
        open(state, "w").write("active\n"); open(log, "w").write("")

    def nuovo_file(contenuto, name="nuovo"):
        p = os.path.join(tmp, name); open(p, "w").write(contenuto); os.chmod(p, 0o755); return p

    VECCHIO, V2, NUOVO = prog("vecchio"), prog("v2"), prog("nuovo")
    reset()
    r = run("--file", nuovo_file(NUOVO), "--sha256", sha(NUOVO))
    check(r.returncode == 0 and rd("vlreflector") == NUOVO, "aggiornamento riuscito: il programma nuovo e' installato (%s)" % r.stderr[-120:])
    check(rd("vlreflector.precedente") == VECCHIO, "la copia di ritorno e' quella di prima")
    check(rd("vlreflector.v2-standard") == V2, "la copia della V2 non si tocca")
    check(open(state).read().strip() == "active" and "stop" in open(log).read(), "il servizio e' stato fermato e riavviato, ed e' attivo")

    reset()
    r = run("--file", nuovo_file(NUOVO), "--sha256", "0" * 64)
    check(r.returncode != 0 and rd("vlreflector") == VECCHIO and "stop" not in open(log).read() and "impronta" in r.stderr, "impronta sbagliata: non installa e non ferma il servizio")
    r = run("--file", nuovo_file(NUOVO), "--sha256", sha(NUOVO).upper())
    check(r.returncode == 0, "l'impronta in maiuscolo va bene")

    reset()
    SENZA = prog("senza", tls=False)
    r = run("--file", nuovo_file(SENZA), "--sha256", sha(SENZA))
    check(r.returncode != 0 and rd("vlreflector") == VECCHIO and "stop" not in open(log).read(), "programma senza HTTPS: non installa")

    reset()
    r = run("--file", nuovo_file(VECCHIO), "--sha256", sha(VECCHIO))
    check(r.returncode == 0 and "gia'" in r.stdout and "stop" not in open(log).read(), "gia' aggiornato: non ferma il servizio")

    reset()
    r = run("--file", nuovo_file(NUOVO), "--sha256", sha(NUOVO), "--prova")
    check(r.returncode == 0 and rd("vlreflector") == VECCHIO and rd("vlreflector.precedente") is None and "stop" not in open(log).read(), "--prova: controlla senza cambiare niente")

    reset()
    r = run("--file", nuovo_file(NUOVO))
    check(r.returncode != 0 and "--sha256" in r.stderr and rd("vlreflector") == VECCHIO, "con --file senza impronta rifiuta")
    nuovo_file(NUOVO, "vlreflector")
    open(os.path.join(tmp, "SHA256SUMS"), "w").write("%s  vlreflector\n" % sha(NUOVO))
    r = run("--file", os.path.join(tmp, "vlreflector"))
    check(r.returncode == 0 and rd("vlreflector") == NUOVO, "con SHA256SUMS accanto al file non serve --sha256")

    reset()
    BAD = prog("rotto", bad=True)
    r = run("--file", nuovo_file(BAD), "--sha256", sha(BAD))
    check(r.returncode != 0 and rd("vlreflector") == VECCHIO and open(state).read().strip() == "active", "il servizio non riparte: torna da solo al programma di prima, attivo")
    check("rimetto quella di prima" in r.stderr, "il messaggio dice che e' tornato indietro")

    reset()
    run("--file", nuovo_file(NUOVO), "--sha256", sha(NUOVO))
    r = run("--ripristina")
    check(r.returncode == 0 and rd("vlreflector") == VECCHIO and open(state).read().strip() == "active", "--ripristina: torna al programma di prima")
    r = run("--ripristina-v2")
    check(r.returncode == 0 and rd("vlreflector") == V2, "--ripristina-v2: torna alla V2 standard")
    reset()
    r = run("--ripristina")
    check(r.returncode != 0 and "niente da ripristinare" in r.stderr, "--ripristina senza copia: dice che non c'e' niente")

    # scaricamento da un indirizzo (server locale con vlreflector e SHA256SUMS)
    reset()
    web = os.path.join(tmp, "web"); os.makedirs(web)
    open(os.path.join(web, "vlreflector"), "w").write(NUOVO)
    open(os.path.join(web, "SHA256SUMS"), "w").write("%s  vlreflector\n" % sha(NUOVO))
    cwd = os.getcwd(); os.chdir(web)
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), type("H", (http.server.SimpleHTTPRequestHandler,), {"log_message": lambda *a: None}))
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    os.chdir(cwd)
    base = "http://127.0.0.1:%d" % srv.server_address[1]
    os.chdir(web)
    r = run("--url", base)
    os.chdir(cwd)
    check(r.returncode == 0 and rd("vlreflector") == NUOVO, "scaricamento dall'indirizzo: installato (%s)" % r.stderr[-120:])
    reset()
    open(os.path.join(web, "SHA256SUMS"), "w").write("%s  vlreflector\n" % ("1" * 64))
    r = run("--url", base)
    check(r.returncode != 0 and rd("vlreflector") == VECCHIO, "scaricato ma con impronta diversa: non installa")
    r = run("--url", base + "/non-esiste")
    check(r.returncode != 0 and "scaricamento non riuscito" in r.stderr and rd("vlreflector") == VECCHIO, "indirizzo che non risponde: errore chiaro, niente cambia")
    srv.shutdown()
finally:
    shutil.rmtree(tmp, ignore_errors=True)
print("aggiornamento del reflector: " + ("FALLITE %d prove" % fails if fails else "tutte le prove passate"))
sys.exit(1 if fails else 0)
