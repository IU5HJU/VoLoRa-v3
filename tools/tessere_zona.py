#!/usr/bin/env python3
"""Pacchetto di zona per la mappa offline (docs/mappa-interattiva.md §7 e §15): tessere raster in un file MBTiles.

Le tessere NON si scaricano in massa da tile.openstreetmap.org (Tile Usage Policy): si producono da un estratto OpenStreetMap
(es. Geofabrik) con un generatore di tessere a scelta (tilemaker + stile raster, mapnik, QGIS «Genera tessere XYZ»...) in una cartella z/x/y.png.

  python3 tools/tessere_zona.py crea  cartella-z-x-y  zona.mbtiles --nome "Toscana" [--formato png|jpg]
  python3 tools/tessere_zona.py controlla zona.mbtiles           (struttura, intervallo di zoom, riquadro, peso, attribuzione)

Il file MBTiles ha la tabella `tiles` (zoom_level, tile_column, tile_row in schema TMS, tile_data) e `metadata` (name, format, bounds, minzoom, maxzoom,
attribution). L'app lo carica in memoria: tenerlo sotto circa 150 MB (una regione a zoom fino a 13-14)."""
import argparse, math, os, re, sqlite3, sys

ATTR = "© OpenStreetMap contributors (ODbL)"


def tile_bounds(z, x, y):
    """Riquadro (ovest, sud, est, nord) di una tessera XYZ."""
    n = 2.0 ** z
    lon = lambda xx: xx / n * 360.0 - 180.0
    lat = lambda yy: math.degrees(math.atan(math.sinh(math.pi * (1 - 2 * yy / n))))
    return lon(x), lat(y + 1), lon(x + 1), lat(y)


def crea(src, out, nome, formato):
    if os.path.exists(out):
        os.remove(out)
    db = sqlite3.connect(out)
    db.executescript("CREATE TABLE metadata (name TEXT, value TEXT); CREATE TABLE tiles (zoom_level INTEGER, tile_column INTEGER, tile_row INTEGER, tile_data BLOB);"
                     "CREATE UNIQUE INDEX tile_index ON tiles (zoom_level, tile_column, tile_row);")
    n = 0; zs = set(); w, s, e, nn = 180.0, 90.0, -180.0, -90.0
    for zd in sorted(os.listdir(src)):
        if not re.fullmatch(r"\d{1,2}", zd):
            continue
        z = int(zd)
        for xd in os.listdir(os.path.join(src, zd)):
            if not re.fullmatch(r"\d+", xd):
                continue
            for fn in os.listdir(os.path.join(src, zd, xd)):
                m = re.fullmatch(r"(\d+)\.(png|jpg|jpeg)", fn)
                if not m:
                    continue
                x, y = int(xd), int(m.group(1))
                if x >= 2 ** z or y >= 2 ** z:
                    continue
                with open(os.path.join(src, zd, xd, fn), "rb") as f:
                    data = f.read()
                db.execute("INSERT OR REPLACE INTO tiles VALUES (?,?,?,?)", (z, x, 2 ** z - 1 - y, data))      # XYZ -> TMS
                a, b, c, d = tile_bounds(z, x, y)
                w, s, e, nn = min(w, a), min(s, b), max(e, c), max(nn, d); zs.add(z); n += 1
    if not n:
        db.close(); os.remove(out); raise SystemExit("nessuna tessera trovata (serve cartella/z/x/y.png)")
    meta = {"name": nome, "format": "jpg" if formato in ("jpg", "jpeg") else "png", "bounds": "%.5f,%.5f,%.5f,%.5f" % (w, s, e, nn), "minzoom": str(min(zs)), "maxzoom": str(max(zs)),
            "attribution": ATTR, "type": "baselayer", "version": "1"}
    db.executemany("INSERT INTO metadata VALUES (?,?)", list(meta.items()))
    db.commit(); db.close()
    print("%s: %d tessere, zoom %d-%d, %.1f MB" % (out, n, min(zs), max(zs), os.path.getsize(out) / 1e6))


def controlla(path):
    db = sqlite3.connect(path)
    problemi = []
    try:
        meta = dict(db.execute("SELECT name, value FROM metadata"))
        n, zmin, zmax = db.execute("SELECT COUNT(*), MIN(zoom_level), MAX(zoom_level) FROM tiles").fetchone()
    except sqlite3.Error as ex:
        raise SystemExit("non e' un MBTiles valido: %s" % ex)
    for k in ("name", "format", "bounds"):
        if k not in meta:
            problemi.append("manca %s nei metadati" % k)
    if "OpenStreetMap" not in meta.get("attribution", ""):
        problemi.append("manca l'attribuzione «© OpenStreetMap contributors» (obbligatoria)")
    mb = os.path.getsize(path) / 1e6
    if mb > 150:
        problemi.append("%.0f MB: oltre i circa 150 MB che l'app tiene in memoria" % mb)
    print("%s: %d tessere, zoom %s-%s, riquadro %s, %.1f MB" % (meta.get("name", "?"), n, zmin, zmax, meta.get("bounds", "?"), mb))
    for p in problemi:
        print("PROBLEMA: " + p)
    return 1 if problemi else 0


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sp = ap.add_subparsers(dest="cmd", required=True)
    c = sp.add_parser("crea"); c.add_argument("cartella"); c.add_argument("mbtiles"); c.add_argument("--nome", required=True); c.add_argument("--formato", default="png")
    k = sp.add_parser("controlla"); k.add_argument("mbtiles")
    a = ap.parse_args()
    if a.cmd == "crea":
        crea(a.cartella, a.mbtiles, a.nome, a.formato)
    else:
        sys.exit(controlla(a.mbtiles))
