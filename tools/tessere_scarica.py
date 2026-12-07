#!/usr/bin/env python3
"""Scarica da un SERVER DI TESSERE TUO (locale) le tessere di una zona in una cartella z/x/y.png, pronta per tools/tessere_zona.py.

  python3 tools/tessere_scarica.py --url http://localhost:8080/tile/{z}/{x}/{y}.png --bbox 10.6,43.2,11.8,44.4 --zoom 5-13 --out tessere --stima
  python3 tools/tessere_scarica.py --url ... --bbox ... --zoom 5-13 --out tessere [--jpg 70]

--bbox ovest,sud,est,nord (gradi). --stima conta le tessere e il peso approssimativo SENZA scaricare nulla.
REGOLA: i server di tessere di OpenStreetMap (tile.openstreetmap.org e simili) NON si usano per scaricare una zona intera (Tile Usage Policy):
lo strumento li rifiuta. Serve un server proprio: vedi docs/mappa-pacchetto-zona.md."""
import argparse, math, os, sys, time, urllib.parse, urllib.request

VIETATI = ("openstreetmap.org", "openstreetmap.de", "osm.org")


def xy(lat, lon, z):
    n = 2 ** z
    lat = max(min(lat, 85.0511), -85.0511)
    return min(n - 1, max(0, int((lon + 180) / 360 * n))), min(n - 1, max(0, int((1 - math.asinh(math.tan(math.radians(lat))) / math.pi) / 2 * n)))


def tessere(bbox, z):
    o, s, e, n = bbox
    x0, y1 = xy(s, o, z); x1, y0 = xy(n, e, z)
    return [(x, y) for x in range(x0, x1 + 1) for y in range(y0, y1 + 1)]


def host_ok(url, consenti):
    h = (urllib.parse.urlparse(url).hostname or "").lower()
    if any(h == v or h.endswith("." + v) for v in VIETATI):
        return False, "il server '%s' e' di OpenStreetMap: scaricare una zona intera da li' e' vietato dalla Tile Usage Policy" % h
    if not consenti and not (h in ("localhost", "127.0.0.1", "::1") or h.startswith(("10.", "192.168.")) or h.startswith("172.") or h.endswith(".local")):
        return False, "'%s' non e' un server locale: se e' tuo (e ne hai il diritto) aggiungi --consenti-host" % h
    return True, ""


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--url", required=True, help="modello con {z} {x} {y}")
    ap.add_argument("--bbox", required=True, help="ovest,sud,est,nord")
    ap.add_argument("--zoom", required=True, help="per esempio 5-13")
    ap.add_argument("--out", default="tessere")
    ap.add_argument("--stima", action="store_true", help="conta e stima il peso, senza scaricare")
    ap.add_argument("--jpg", type=int, default=0, help="converte in JPEG con questa qualita' (50-90): pacchetto piu' leggero (serve Pillow)")
    ap.add_argument("--pausa", type=float, default=0.0, help="secondi fra una richiesta e l'altra")
    ap.add_argument("--consenti-host", action="store_true")
    a = ap.parse_args(argv)
    ok, why = host_ok(a.url, a.consenti_host)
    if not ok:
        print("RIFIUTATO: " + why, file=sys.stderr); return 2
    try:
        bbox = [float(v) for v in a.bbox.split(",")]; z0, z1 = [int(v) for v in a.zoom.split("-")]
        assert len(bbox) == 4 and bbox[0] < bbox[2] and bbox[1] < bbox[3] and 0 <= z0 <= z1 <= 19
    except Exception:
        print("RIFIUTATO: --bbox ovest,sud,est,nord e --zoom da-a (per esempio 5-13)", file=sys.stderr); return 2
    tot = 0
    for z in range(z0, z1 + 1):
        n = len(tessere(bbox, z)); tot += n
        print("zoom %2d: %6d tessere" % (z, n))
    print("totale: %d tessere; peso INDICATIVO %.0f-%.0f MB (PNG di strade 10-30 kB l'una; con --jpg circa la meta')" % (tot, tot * 10 / 1000, tot * 30 / 1000))
    if tot > 400000:
        print("ATTENZIONE: oltre 400000 tessere: restringi la zona o abbassa lo zoom massimo", file=sys.stderr)
    if a.stima:
        return 0
    if a.jpg:
        from PIL import Image
        import io
    fatte = errori = 0
    for z in range(z0, z1 + 1):
        for x, y in tessere(bbox, z):
            ext = "jpg" if a.jpg else "png"
            dst = os.path.join(a.out, str(z), str(x), "%d.%s" % (y, ext))
            if os.path.exists(dst):
                fatte += 1; continue
            try:
                with urllib.request.urlopen(a.url.format(z=z, x=x, y=y), timeout=30) as r:
                    data = r.read()
                if a.jpg:
                    buf = io.BytesIO(); Image.open(io.BytesIO(data)).convert("RGB").save(buf, "JPEG", quality=a.jpg); data = buf.getvalue()
            except Exception as ex:
                errori += 1
                if errori <= 5:
                    print("errore %d/%d/%d: %s" % (z, x, y, ex), file=sys.stderr)
                continue
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, "wb") as f:
                f.write(data)
            fatte += 1
            if fatte % 500 == 0:
                print("%d/%d" % (fatte, tot), flush=True)
            if a.pausa:
                time.sleep(a.pausa)
    print("fatto: %d tessere in '%s', %d errori" % (fatte, a.out, errori))
    return 1 if errori else 0


if __name__ == "__main__":
    sys.exit(main())
