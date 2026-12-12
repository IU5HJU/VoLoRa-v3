"""Prove del programma tools/e28_config.py e della sua logica (tools/e28_spettro.py) con moduli finti: python3 tests/app/test_e28_config.py
La parte con la finestra apre una finestra vera (serve un display: DISPLAY=:0); senza display viene saltata e lo si dice."""
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
sys.path.insert(0, os.path.join(HERE, "..", "..", "app"))
import e28_spettro as sp  # noqa: E402
import e28_config as ec  # noqa: E402
import ebyte_e28 as eb  # noqa: E402
from volora_misure import uartlink as ul  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


# ---- logica dello spettro ------------------------------------------------------------------------------------------------------------------
check([sp.wifi_center(c) for c in (1, 6, 11, 13, 14)] == [2412, 2437, 2462, 2472, 2484], "canali Wi-Fi: 1=2412, 6=2437, 11=2462, 13=2472, 14=2484 MHz")
nets = sp.parse_nmcli("7:2442 MHz:94\n11:2462 MHz:69\n36:5180 MHz:80\nrotta\n1:2412 MHz:abc\n1:2412 MHz:42\n")
check(nets == [(2442.0, 94.0), (2462.0, 69.0), (2412.0, 42.0)], "parse_nmcli: tiene solo le reti a 2,4 GHz e salta le righe rotte")
occ = dict(sp.occupancy(nets))
check(occ[2442] == 94 and occ[2452] == 94 and occ[2432] == 94 and occ[2453] == 69 and occ[2473] == 0 and occ[2431] == 0 and occ[2412] == 42 and occ[2500] == 0,
      "occupazione: una rete copre ±10 MHz dal centro, il resto resta a 0")
check(sp.channel_counts(nets)[7] == 1 and sp.channel_counts(nets)[1] == 1 and sum(sp.channel_counts(nets).values()) == 3, "reti per canale Wi-Fi")
check(sp.color_for(0) != sp.color_for(100) and sp.color_for(0).startswith("#") and sp.color_for(-5) == sp.color_for(0) and sp.color_for(500) == sp.color_for(100),
      "colori: libero diverso da occupato, valori fuori scala tagliati")
st = sp.rssi_stats(bytes([157, 160, 157, 200]))
check(st["n"] == 4 and st["mediana"] == 158.5 and st["max"] == 200 and st["min"] == 157 and sp.rssi_stats(b"") is None, "statistiche RSSI e caso vuoto")
check(sp.grid_mhz(7) == [2400, 2405, 2410, 2415, 2420, 2425, 2430, 2435, 2440, 2445, 2450], "griglia a 2M: passo 5 MHz")
check(sp.grid_mhz(6)[:3] == [2400, 2403, 2406] and sp.grid_mhz(4)[:3] == [2400, 2402, 2404] and len(sp.grid_mhz(3)) == 51, "griglia a 1M (passo 3), 50k (passo 2) e 10k (passo 1, 51 punti)")
tmp = tempfile.mkdtemp()
mp = os.path.join(tmp, "m.csv")
sp.save_measure(mp, dict(mhz=2430, mediana=157, p90=161, max=197, n=300, data="2026-12-12", nota="prova"))
sp.save_measure(mp, dict(mhz=2400, mediana=166, p90=170, max=191, n=300))
check([m["mhz"] for m in sp.load_measures(mp)] == [2430.0, 2400.0], "misure RSSI: salvate in coda e rilette")
bad = os.path.join(tmp, "altro.csv")
open(bad, "w").write("a,b\n1,2\n")
try:
    sp.save_measure(bad, dict(mhz=1))
    ok = False
except ValueError:
    ok = open(bad).read() == "a,b\n1,2\n"
check(ok, "un CSV con altre colonne non viene toccato")
check(sp.load_measures(os.path.join(tmp, "non_esiste.csv")) == [], "file di misure mancante: lista vuota")
seed = sp.load_measures(ec.REPO_MEASURES)
check([m["mhz"] for m in seed] == [2400, 2405, 2410, 2415, 2424, 2430] and seed[-1]["mediana"] == 157, "il CSV delle misure del 12/12/2026 si legge (6 frequenze)")
text, err = sp.wifi_scan(run=lambda *a, **k: (_ for _ in ()).throw(FileNotFoundError("nmcli")))
check(text == [] and "scansione Wi-Fi non riuscita" in err, "nmcli assente: errore dichiarato, nessuna eccezione")

# ---- ponticelli e permessi -----------------------------------------------------------------------------------------------------------------
check(ec.jumper_text(3) == "M2 APERTO · M1 APERTO · M0 APERTO" and ec.jumper_text(0) == "M2 APERTO · M1 CHIUSO · M0 CHIUSO" and ec.jumper_text(1) == "M2 APERTO · M1 CHIUSO · M0 APERTO",
      "ponticelli: modo 3 tutti aperti, modo 0 M2 aperto M1 M0 chiusi, modo 1 M2 e M0 aperti M1 chiuso (come provato sulla scheda)")
check(ec.chan_for_mhz(2430, 7, 115200) == (6, None) and ec.chan_for_mhz(2425, 5, 115200)[0] is None and ec.chan_for_mhz(2455, 7, 115200)[0] is None
      and ec.chan_for_mhz(2426, 5, 115200) == (13, None), "frequenza -> canale: 2430 = CHAN 6 a 2M; 2425 non è sulla griglia a 100k; 2455 fuori banda")


class St:
    def __init__(self, gid, mode=0o660):
        self.st_gid, self.st_mode = gid, mode


def pa(stat, access, groups):
    return ec.port_access("/dev/ttyUSB9", stat=stat, access=lambda p, m: access, groups=lambda: groups)[0]


def missing(p):
    raise FileNotFoundError(p)


check(pa(missing, False, []) == "assente" and pa(lambda p: St(20), True, [20]) == "ok" and pa(lambda p: St(0, 0o600), False, [20]) == "attesa"
      and pa(lambda p: St(20), False, [1000]) == "gruppo" and pa(lambda p: St(20), False, [20]) == "altro", "permessi: assente, ok, root:root in attesa, gruppo mancante, altro")
check("sudo usermod -aG" in ec.port_access("/x", stat=lambda p: St(20), access=lambda p, m: False, groups=lambda: [1000])[1], "gruppo mancante: il programma scrive il comando da eseguire")
calls = []


def flaky(port, baud, parity):
    calls.append(1)
    if len(calls) < 3:
        raise PermissionError(13, "Permission denied")
    return "stream"


msgs = []
check(ec.open_wait(flaky, "/dev/ttyUSB9", 9600, "N", msgs.append, timeout=5, pause=0.01) == "stream" and len(calls) == 3 and len(msgs) == 1, "open_wait: aspetta la porta e riprova")
try:
    ec.open_wait(lambda *a: (_ for _ in ()).throw(PermissionError(13, "x")), "/dev/ttyUSB9", 9600, "N", msgs.append, timeout=0.05, pause=0.01)
    ok = False
except PermissionError:
    ok = True
check(ok, "open_wait: dopo il tempo massimo l'errore arriva")

# ---- finestra con moduli finti --------------------------------------------------------------------------------------------------------------
try:
    import tkinter as tk
    root = tk.Tk()
except Exception as e:      # noqa: BLE001
    print(f"SALTATA la parte con la finestra: nessun display ({e})")
    root = None

if root is not None:
    class Rssi:
        def __init__(self):
            self.n = 0

        def write(self, b):
            pass

        def read(self, n=64):
            import time
            time.sleep(0.05)
            self.n += 1
            return bytes([0x9d, 0x9e, 0x9c][self.n % 3:self.n % 3 + 1])

        def close(self):
            pass

    mods = {"C1": ul.FakeConfigModule(), "C2": ul.FakeConfigModule()}
    pair = ul.FakeModulePair(seed=2)
    ends = {"TX": pair.a, "RX": pair.b}
    asked = []
    answer = [True]

    def opener(port, baud, parity):
        if port in mods:
            return mods[port]
        if port == "R":
            return Rssi()
        return ends[port]

    def ask(msg):
        asked.append(msg)
        return answer[0]

    um = os.path.join(tmp, "utente.csv")
    app = ec.App(root, opener=opener, scan=lambda: ([(2442.0, 94.0), (2412.0, 40.0)], None), ask=ask, user_measures=um, ports=["C1", "C2"], wait_timeout=2)
    log = lambda: app.txt.get("1.0", "end")      # noqa: E731
    app.root.update()
    check(len(app.cv.find_all()) > 100 and len(app.jv.find_all()) > 20, "disegno iniziale: spettro, canali Wi-Fi, riga del modulo e pannello dei ponticelli")
    check("Controlla permessi" in str([w.cget("text") for w in app.root.winfo_children()[0].winfo_children() if hasattr(w, "cget") and w.winfo_class() == "TButton"]),
          "c'è il pulsante «Controlla permessi»")
    check(len(app.measures) == 6, "all'avvio ci sono le 6 misure RSSI del 12/12/2026")
    app.do_wifi()
    app.wait_idle()
    check(len(app.nets) == 2 and "2 reti" in log(), "aggiorna Wi-Fi: 2 reti lette e disegnate")
    # leggi: moduli di fabbrica
    app.do_leggi()
    app.wait_idle()
    check("M2 APERTO · M1 APERTO · M0 APERTO" in asked[-1] and "MODO 3" in asked[-1] and app.need_mode == 3, "leggi: la richiesta dice quali ponticelli aprire (modo 3) e il riquadro del modo 3 si evidenzia")
    check(log().count("DIVERSO dai valori di progetto") == 2 and "2424 MHz" in log(), "leggi: i moduli di fabbrica (2424 MHz) risultano diversi dai valori di progetto")
    # scrivi con i valori di progetto
    app.do_scrivi()
    app.wait_idle()
    cfg = [eb.parse_config(mods[k].cfg) for k in ("C1", "C2")]
    check(all(c["chan"] == 6 and c["air_code"] == 7 and c["baud"] == 115200 and c["power_dbm"] == 17 for c in cfg), "scrivi: i due moduli hanno 2430 MHz (CHAN 6), 2M, 115200, 17 dBm")
    check(log().count("OK, ora mettilo in MODO 0") == 2 and app.mod_freq["C1"][0] == 2430, "scrivi: rilettura confermata e frequenza segnata sullo spettro")
    app.do_leggi()
    app.wait_idle()
    check(log().count("uguale ai valori di progetto") == 2, "rileggendo: uguali ai valori di progetto")
    # rifiuto dei ponticelli: non si scrive
    before = bytes(mods["C1"].cfg)
    app.v["mhz"].set("2420")
    answer[0] = False
    app.do_scrivi()
    app.wait_idle()
    check(bytes(mods["C1"].cfg) == before, "se non confermi i ponticelli non si scrive nulla")
    answer[0] = True
    # frequenze non valide
    n = len(asked)
    for air, mhz, frag in (("100k", "2425", "griglia"), ("2M (FSK)", "2455", "fuori dalla banda"), ("2M (FSK)", "abc", "numero")):
        app.v["air"].set(air)
        app.v["mhz"].set(mhz)
        app.do_scrivi()
        app.wait_idle()
        check(frag in log().strip().splitlines()[-1], f"scrivi {air} {mhz}: rifiutato ({frag})")
    check(len(asked) == n, "frequenze non valide: nessuna richiesta di ponticelli")
    # RSSI
    app.set_reference()
    app.v["a"].set("R")
    app.v["secs"].set("1")
    k0 = len(app.measures)
    app.do_rssi()
    app.wait_idle()
    check("M2 APERTO · M1 CHIUSO · M0 APERTO" in asked[-1] and len(app.measures) == k0 + 1 and sp.load_measures(um)[-1]["mhz"] == 2430, "RSSI: richiesta del modo 1, misura aggiunta allo spettro e salvata")
    check(app.measures[-1]["mediana"] in (156.0, 157.0, 158.0) and "NON in dBm" in log(), "RSSI: statistiche dei byte grezzi, dichiarato che non sono dBm")
    # prova A->B
    app.v["a"].set("TX")
    app.v["b"].set("RX")
    app.v["frames"].set("10")
    app.v["size"].set("50")
    app.v["pause"].set("0.01")
    app.do_prova()
    app.wait_idle(120)
    check("M2 APERTO · M1 CHIUSO · M0 CHIUSO" in asked[-1] and "UARTSUM inviati=10 ricevuti=10" in log(), "prova A→B: richiesta del modo 0 e 10 frame su 10")
    check(len(app.cv.find_all()) > 100, "lo spettro si ridisegna dopo le operazioni")
    app.v["a"].set("")
    app.v["b"].set("")
    app.do_leggi()
    app.flush()
    check("scegli almeno la porta" in log(), "senza porte: messaggio chiaro")
    root.destroy()

print("E28_CONFIG: " + ("tutto ok" if fails == 0 else f"{fails} FALLITE"))
sys.exit(1 if fails else 0)
