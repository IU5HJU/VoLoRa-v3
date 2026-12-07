"""Rubrica della zona: tools/rubrica_da_reflector.py produce un file che l'app (site/mappa-core.js) accetta.   python3 tests/sim/test_rubrica.py"""
import json, os, subprocess, sys, tempfile
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
fails = 0
def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    fails += 0 if c else 1
st = {"reflector": {"name": "prova"}, "clients": [{"call": "i0aaa-n1", "label": "Firenze", "lat": 43.78, "lon": 11.25}, {"call": "I0BBB", "label": ""}, {"call": "I0CCC-N3", "lat": "x", "lon": 1}]}
with tempfile.TemporaryDirectory() as d:
    f = os.path.join(d, "s.json"); json.dump(st, open(f, "w"))
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "rubrica_da_reflector.py"), "--file", f, "--zona", "Toscana"], capture_output=True, text=True)
    check(r.returncode == 0, "lo strumento gira")
    out = json.loads(r.stdout)
    check(out["formato"] == "vl-rubrica-1" and out["zona"] == "Toscana", "formato e zona")
    check([n["call"] for n in out["nodi"]] == ["I0AAA-N1"], "solo i nodi con posizione valida, nominativo maiuscolo")
    js = os.path.join(d, "t.js"); open(js, "w").write("const C=require(%r);const r=C.parseRubrica(require('fs').readFileSync(%r,'utf8'));console.log(r&&r.nodi.length)" % (os.path.join(ROOT, "site", "mappa-core.js"), os.path.join(d, "r.json")))
    open(os.path.join(d, "r.json"), "w").write(r.stdout)
    n = subprocess.run(["node", js], capture_output=True, text=True).stdout.strip()
    check(n == "1", "l'app (mappa-core.js) accetta il file")
print(f"{fails} prove fallite" if fails else "rubrica: tutte le prove passate")
sys.exit(1 if fails else 0)
