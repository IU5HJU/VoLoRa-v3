#!/usr/bin/env python3
"""Prepara la rubrica della zona (pacchetto di zona per la mappa offline) dai nodi che un reflector pubblica con la loro posizione.
   python3 tools/rubrica_da_reflector.py http://reflector.example:8081 [--zona NOME] [--tutti] > rubrica-zona.json
   python3 tools/rubrica_da_reflector.py --file status.json ...        (da un /status.json salvato)
Solo i nodi con posizione dichiarata (QTH). Formato 'vl-rubrica-1': { formato, zona, creata, nodi: [{ call, label, lat, lon }] }.
L'app la carica nella sezione Mappa; senza Internet i nodi compaiono tratteggiati e il loro nominativo serve a piazzare chi si sente via radio."""
import argparse, json, sys, time, urllib.request


def da_status(st):
    nodi = []
    for c in st.get("clients", []):
        if isinstance(c.get("lat"), (int, float)) and isinstance(c.get("lon"), (int, float)) and c.get("call"):
            nodi.append({"call": str(c["call"]).upper(), "label": c.get("label") or "", "lat": round(float(c["lat"]), 5), "lon": round(float(c["lon"]), 5)})
    nodi.sort(key=lambda n: n["call"])
    return nodi


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("url", nargs="?", help="indirizzo della pagina pubblica del reflector (porta --public-web)")
    ap.add_argument("--file", help="un /status.json salvato, al posto dell'indirizzo")
    ap.add_argument("--zona", default="")
    ap.add_argument("--tutti", action="store_true", help="anche i nodi non collegati adesso (il reflector pubblica solo quelli collegati: ignorato)")
    a = ap.parse_args(argv)
    if a.file:
        st = json.load(open(a.file, encoding="utf-8"))
    elif a.url:
        with urllib.request.urlopen(a.url.rstrip("/") + "/status.json", timeout=15) as r:
            st = json.loads(r.read().decode("utf-8"))
    else:
        ap.error("serve l'indirizzo del reflector o --file")
    out = {"formato": "vl-rubrica-1", "zona": a.zona or (st.get("reflector") or {}).get("name", ""), "creata": time.strftime("%Y-%m-%d"), "nodi": da_status(st)}
    json.dump(out, sys.stdout, ensure_ascii=False, indent=1)
    sys.stdout.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
