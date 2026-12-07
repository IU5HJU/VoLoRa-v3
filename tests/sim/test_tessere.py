"""Pacchetto di zona: tools/tessere_zona.py crea un MBTiles valido (schema TMS, metadati, attribuzione) e lo controlla.   python3 tests/sim/test_tessere.py"""
import math, os, sqlite3, subprocess, sys, tempfile
from PIL import Image
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
TOOL = os.path.join(ROOT, "tools", "tessere_zona.py")
fails = 0
def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    fails += 0 if c else 1

def xy(lat, lon, z):
    n = 2 ** z
    return int((lon + 180) / 360 * n), int((1 - math.asinh(math.tan(math.radians(lat))) / math.pi) / 2 * n)

def genera(cartella, lat0=43.4, lat1=44.3, lon0=10.7, lon1=11.7, z0=6, z1=11):
    n = 0
    for z in range(z0, z1 + 1):
        xa, yb = xy(lat0, lon0, z); xb, ya = xy(lat1, lon1, z)
        for x in range(xa, xb + 1):
            for y in range(ya, yb + 1):
                d = os.path.join(cartella, str(z), str(x)); os.makedirs(d, exist_ok=True)
                Image.new("RGB", (256, 256), (200 + (x * 7) % 55, 220, 180 + (y * 5) % 70)).save(os.path.join(d, f"{y}.png")); n += 1
    return n

if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "t"); n = genera(src)
        out = os.path.join(d, "zona.mbtiles")
        r = subprocess.run([sys.executable, TOOL, "crea", src, out, "--nome", "Prova"], capture_output=True, text=True)
        check(r.returncode == 0 and os.path.exists(out), "crea: il pacchetto nasce " + r.stdout.strip())
        db = sqlite3.connect(out)
        check(db.execute("SELECT COUNT(*) FROM tiles").fetchone()[0] == n, f"tutte le {n} tessere sono dentro")
        meta = dict(db.execute("SELECT name, value FROM metadata"))
        check(meta["minzoom"] == "6" and meta["maxzoom"] == "11" and "OpenStreetMap" in meta["attribution"] and meta["format"] == "png", "metadati: zoom, formato, attribuzione")
        x, y = xy(43.78, 11.25, 8)
        check(db.execute("SELECT COUNT(*) FROM tiles WHERE zoom_level=8 AND tile_column=? AND tile_row=?", (x, 2 ** 8 - 1 - y)).fetchone()[0] == 1, "la riga e' in schema TMS (y capovolta)")
        b = [float(v) for v in meta["bounds"].split(",")]
        check(b[0] < 10.8 and b[2] > 11.6 and b[1] < 43.5 and b[3] > 44.2, "riquadro che copre la zona: " + meta["bounds"])
        r = subprocess.run([sys.executable, TOOL, "controlla", out], capture_output=True, text=True)
        check(r.returncode == 0, "controlla: nessun problema " + r.stdout.strip())
        bad = os.path.join(d, "x.mbtiles"); open(bad, "w").write("non sqlite")
        r = subprocess.run([sys.executable, TOOL, "controlla", bad], capture_output=True, text=True)
        check(r.returncode != 0, "controlla: un file qualsiasi viene rifiutato")
        db.execute("UPDATE metadata SET value='altro' WHERE name='attribution'"); db.commit(); db.close()
        r = subprocess.run([sys.executable, TOOL, "controlla", out], capture_output=True, text=True)
        check(r.returncode == 1 and "attribuzione" in r.stdout, "controlla: senza attribuzione OpenStreetMap segnala il problema")
    print(f"{fails} prove fallite" if fails else "tessere: tutte le prove passate")
    sys.exit(1 if fails else 0)
