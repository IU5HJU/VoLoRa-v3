"""Prove dello strumento tools/prova_e28.py con moduli finti: python3 tests/app/test_prova_e28.py"""
import io
import os
import sys
import tempfile
import contextlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
sys.path.insert(0, os.path.join(HERE, "..", "..", "app"))
import prova_e28 as pe  # noqa: E402
from volora_misure import uartlink as ul  # noqa: E402
import ebyte_e28 as eb  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


lines = []
pe.out = lines.append
pe.ask = lambda m: ""
cfgmods = {"C1": ul.FakeConfigModule(), "C2": ul.FakeConfigModule()}
pair = ul.FakeModulePair(seed=3)
ends = {"TX": pair.a, "RX": pair.b}


state = {"mode3": False}


def opener(port, baud, parity):
    if state["mode3"]:
        return cfgmods[{"TX": "C1", "RX": "C2"}.get(port, port)]
    return cfgmods[port] if port in cfgmods else ends[port]


pe.opener = opener
tmp = tempfile.mkdtemp()
csvp = os.path.join(tmp, "p.csv")

# leggi: valori di fabbrica
lines.clear()
check(pe.main(["--si", "leggi", "C1"]) == 0 and any("uguale ai valori di fabbrica" in x for x in lines), "leggi: configurazione di fabbrica riconosciuta")
# scrivi e rilettura
lines.clear()
rc = pe.main(["--si", "scrivi", "C1", "--canale", "20", "--aria", "4", "--potenza", "17"])
cfg = eb.parse_config(cfgmods["C1"].cfg)
check(rc == 0 and cfg["chan"] == 20 and cfg["air_code"] == 4 and cfg["power_dbm"] == 17, "scrivi: canale 20 (2440 MHz), 50k, 17 dBm scritti e riletti")
lines.clear()
check(pe.main(["--si", "scrivi", "C1", "--canale", "30", "--aria", "4"]) == 2, "scrivi: un canale fuori dalla banda 2400-2450 MHz e' rifiutato (30 x 2 MHz = 2460)")
lines.clear()
check(pe.main(["--si", "scrivi", "C1", "--canale", "20", "--aria", "3", "--potenza", "20", "--aria", "9"]) == 2, "scrivi: velocita' d'aria non valida rifiutata")
lines.clear()
rc = pe.main(["--si", "leggi", "C1"])
check(rc == 0 and any("diverso dai valori di fabbrica" in x for x in lines), "leggi: segnala le differenze dalla fabbrica")
# prova A->B
lines.clear()
rc = pe.main(["--si", "--csv", csvp, "prova", "TX", "RX", "--frame", "30", "--pausa", "0.005", "--attesa", "1"])
check(rc == 0 and any(x.startswith("UARTSUM inviati=30 ricevuti=30") for x in lines), "prova: 30 su 30 con il modulo finto")
rows = open(csvp, encoding="utf-8").read().splitlines()
check(len(rows) == 2 and rows[0].startswith("tempo;prova;aria") and ";A->B;" in rows[1], "prova: una riga nel CSV con l'intestazione")
# pacchetto
lines.clear()
pe.main(["--si", "--csv", csvp, "pacchetto", "TX", "RX", "--frame", "5", "--pausa", "0.001", "--attesa", "0.5"])
check(sum("payload" in x for x in lines) == 14, "pacchetto: 14 lunghezze provate")
# pacchetto con seriale lenta: nessuna latenza negativa e nessuna perdita finta
pair2 = ul.FakeModulePair(seed=8, bps=96000)
pe.opener = lambda port, baud, parity: {"TX": pair2.a, "RX": pair2.b}[port]
lines.clear()
pe.main(["--si", "--csv", csvp, "pacchetto", "TX", "RX", "--frame", "20", "--pausa", "0.001", "--attesa", "0.3", "--baud", "115200"])
righe = [x for x in lines if x.startswith("payload")]
check(len(righe) == 14 and all("ricevuti=20 " in x for x in righe), "pacchetto con seriale lenta: 20 su 20 a tutte le 14 lunghezze")
check(all("lat_medio=-" not in x for x in righe), "pacchetto: nessuna latenza media negativa")
pe.opener = opener
# giri
def ask_mode(msg):
    state["mode3"] = "MODO 3" in " ".join(lines[-1:])


pe.ask = ask_mode
lines.clear()
rc = pe.main(["--csv", csvp, "giri", "TX", "RX", "--frame", "10", "--pausa", "0.002", "--attesa", "0.5", "--aria-lista", "3,7", "--mhz", "2430"])
check(rc == 0 and sum(x.startswith("   2M") or x.startswith("   10k") or "UARTSUM" in x for x in lines) >= 2, "giri: due velocita' provate con riconfigurazione")
check(eb.parse_config(cfgmods["C2"].cfg)["air_code"] == 7 and eb.parse_config(cfgmods["C2"].cfg)["power_dbm"] == 17, "giri: i due moduli sono rimasti a 2M e 17 dBm")
check(eb.channel_mhz(eb.parse_config(cfgmods["C2"].cfg)["chan"], 7, 9600) == 2430, "giri: e a 2430 MHz")
lines.clear()
check(pe.main(["giri", "TX", "RX", "--aria-lista", "0"]) == 2, "giri: velocita' 0 rifiutata")
# giri a frequenza fissa: stessa frequenza a ogni velocita', mai fuori banda
for code, step in ((3, 1), (4, 2), (5, 2), (6, 3), (7, 5)):
    chan, err = pe.chan_for_mhz(2430, code, 9600)
    check(err is None and eb.channel_mhz(chan, code, 9600) == 2430, f"giri: 2430 MHz a {eb.AIR_NAMES[code]} -> canale {chan} (passo {step} MHz)")
lines.clear()
check(pe.main(["giri", "TX", "RX", "--aria-lista", "3,7", "--mhz", "2455"]) == 2 and any("fuori dalla banda" in x for x in lines), "giri: 2455 MHz fuori banda rifiutata prima di toccare i moduli")
lines.clear()
check(pe.main(["giri", "TX", "RX", "--aria-lista", "3,7", "--mhz", "2431"]) == 2 and any("griglia" in x for x in lines), "giri: 2431 MHz non e' sulla griglia a 2M (passo 5 MHz): rifiutata prima di toccare i moduli")
lines.clear()
check(pe.main(["giri", "TX", "RX", "--aria-lista", "3", "--mhz", "2424.5"]) == 2, "giri: 2424,5 MHz non e' sulla griglia a 10k: rifiutata")
# rssi
class Rssi:
    def __init__(self): self.n = 0
    def read(self, n=64): self.n += 1; import time; time.sleep(0.01); return bytes([0xB0 + self.n % 3])
    def write(self, b): pass
    def close(self): pass
pe.opener = lambda p, b, par: Rssi()
lines.clear()
check(pe.main(["--si", "rssi", "X", "--secondi", "0.3"]) == 0 and any("valori distinti" in x for x in lines), "rssi: byte grezzi mostrati")
# nessuna risposta in modo configurazione
class Mute:
    def read(self, n=256): import time; time.sleep(0.05); return b""
    def write(self, b): pass
    def close(self): pass
pe.opener = lambda p, b, par: Mute()
lines.clear()
check(pe.main(["--si", "leggi", "X"]) == 1 and any(x.startswith("ERR nessuna risposta") for x in lines), "leggi: modulo muto -> messaggio con le cause probabili")
print("PROVA_E28: " + ("tutto ok" if not fails else f"{fails} falliti"))
sys.exit(1 if fails else 0)
