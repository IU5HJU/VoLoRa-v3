"""Logica (senza interfaccia) del programma di configurazione dei moduli E28: spettro 2400-2500 MHz, canali Wi-Fi, misure RSSI, griglia del modulo.
Provata sul PC (tests/app/test_e28_config.py).

Che cosa e' vero e che cosa no (docs/e28-riferimento.md):
- Canali Wi-Fi 2,4 GHz: canale n = 2407 + 5 n MHz (n = 1..13, i canali italiani), larghezza nominale 20 MHz (standard; 22 MHz per il solo 802.11b). NON e' una misura.
- Occupazione: si ricava dalle reti Wi-Fi viste da QUESTO computer (NetworkManager, qualita' 0-100, NON dBm). Non vede il Bluetooth, i forni a microonde ecc.
  Non e' una misura del modulo E28: il modulo non ha uno spettro, in modo 1 legge un solo canale alla volta (sezione 10b di docs/modulo-2g4-uart.md).
- Larghezza di banda occupata dal segnale del modulo: NON NOTA (non e' nei nostri dati); si disegna solo il passo fra i canali, che e' del manuale."""
import colorsys
import csv
import os
import statistics
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ebyte_e28 as eb  # noqa: E402

BAND_LO, BAND_HI = 2400, 2500          # campo del modulo (manuale)
HAM_LO, HAM_HI = 2400, 2450            # banda di lavoro del progetto
WIFI_WIDTH_MHZ = 20.0                  # larghezza nominale di un canale Wi-Fi OFDM
WIFI_CHANNELS = tuple(range(1, 14))    # canali 1-13 (Italia)


def wifi_center(ch):
    """Frequenza centrale in MHz del canale Wi-Fi 2,4 GHz n (1..13; il 14 e' a 2484 MHz)."""
    return 2484 if ch == 14 else 2407 + 5 * ch


def parse_nmcli(text):
    """Righe di `nmcli -t -f CHAN,FREQ,SIGNAL dev wifi list` ('7:2442 MHz:94') -> [(MHz, segnale 0-100)] delle sole reti a 2,4 GHz."""
    nets = []
    for line in text.splitlines():
        parts = line.strip().split(":")
        if len(parts) < 3:
            continue
        try:
            mhz = float(parts[1].replace("MHz", "").strip())
            sig = float(parts[2])
        except ValueError:
            continue
        if BAND_LO <= mhz <= BAND_HI + 10:
            nets.append((mhz, max(0.0, min(100.0, sig))))
    return nets


def wifi_scan(run=subprocess.run):
    """Reti Wi-Fi viste da questo computer: ([(MHz, segnale)], errore o None). Serve nmcli (NetworkManager)."""
    try:
        r = run(["nmcli", "-t", "-f", "CHAN,FREQ,SIGNAL", "dev", "wifi", "list"], capture_output=True, text=True, timeout=30)
    except (OSError, subprocess.SubprocessError) as e:
        return [], f"scansione Wi-Fi non riuscita ({e.__class__.__name__}: {e})"
    if r.returncode != 0:
        return [], f"nmcli ha risposto con errore: {(r.stderr or r.stdout).strip()[:200]}"
    return parse_nmcli(r.stdout), None


def occupancy(nets, lo=BAND_LO, hi=BAND_HI):
    """Per ogni MHz da lo a hi il segnale piu' forte fra le reti il cui canale (±10 MHz dal centro) copre quel MHz. Lista di (mhz, 0-100)."""
    half = WIFI_WIDTH_MHZ / 2
    out = []
    for f in range(lo, hi + 1):
        out.append((f, max([s for (c, s) in nets if abs(f - c) <= half] or [0.0])))
    return out


def channel_counts(nets):
    """Quante reti ci sono per ogni canale Wi-Fi 1-13 (la rete conta sul canale il cui centro e' piu' vicino)."""
    counts = {ch: 0 for ch in WIFI_CHANNELS}
    for c, _ in nets:
        best = min(WIFI_CHANNELS, key=lambda ch: abs(wifi_center(ch) - c))
        if abs(wifi_center(best) - c) <= 2.5:
            counts[best] += 1
    return counts


def color_for(v):
    """Colore esadecimale per un valore 0-100: verde (libero) -> giallo -> rosso (occupato)."""
    v = max(0.0, min(100.0, v))
    r, g, b = colorsys.hsv_to_rgb((1.0 - v / 100.0) * 120.0 / 360.0, 0.85, 0.92)
    return "#%02x%02x%02x" % (int(r * 255), int(g * 255), int(b * 255))


def rssi_stats(raw):
    """Statistiche dei byte RSSI grezzi (modo 1). NON calibrati in dBm."""
    if not raw:
        return None
    s = sorted(raw)
    n = len(s)
    return {"n": n, "min": s[0], "mediana": statistics.median(s), "media": round(statistics.mean(s), 1), "p90": s[int(n * 0.9)], "max": s[-1]}


def grid_mhz(air_code, baud=9600, lo=HAM_LO, hi=HAM_HI):
    """Frequenze della griglia del modulo (2400 + CHAN × passo) dentro lo..hi MHz."""
    step = eb.channel_step_mhz(air_code, baud)
    return [2400 + c * step for c in range(0, eb.max_channel(air_code, baud) + 1) if lo <= 2400 + c * step <= hi]


MEASURE_COLUMNS = ["mhz", "mediana", "p90", "max", "n", "data", "nota"]


def load_measures(path):
    """Misure RSSI del modulo salvate (file CSV con le colonne MEASURE_COLUMNS). File mancante o rotto: lista vuota."""
    try:
        with open(path, newline="", encoding="utf-8") as f:
            rows = []
            for r in csv.DictReader(f):
                try:
                    rows.append({"mhz": float(r["mhz"]), "mediana": float(r["mediana"]), "p90": float(r["p90"]), "max": float(r["max"]),
                                 "n": int(r["n"]), "data": r.get("data", ""), "nota": r.get("nota", "")})
                except (KeyError, ValueError):
                    continue
            return rows
    except OSError:
        return []


def save_measure(path, row):
    """Aggiunge una misura al file; rifiuta un file con altre colonne (non lo rovina)."""
    new = not os.path.exists(path) or os.path.getsize(path) == 0
    if not new:
        with open(path, newline="", encoding="utf-8") as f:
            head = next(csv.reader(f), [])
        if head != MEASURE_COLUMNS:
            raise ValueError(f"{path} ha altre colonne: non lo modifico")
    with open(path, "a", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=MEASURE_COLUMNS)
        if new:
            w.writeheader()
        w.writerow({k: row.get(k, "") for k in MEASURE_COLUMNS})
