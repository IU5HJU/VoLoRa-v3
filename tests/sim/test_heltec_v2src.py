"""Voce V2 sulla Heltec WiFi LoRa 32 V3 (firmware/v3/lib/v2src_heltec): la copia di radio_lora.cpp e' aggiornata rispetto alla v2 (cambia solo l'interruttore d'antenna), i collegamenti puntano ai file della v2 e i pin audio non
vanno in conflitto fra loro ne' con quelli della scheda (radio, OLED, batteria, tasti).   python3 -I tests/sim/test_heltec_v2src.py"""
import os
import re
import subprocess
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
LIB = os.path.join(ROOT, "firmware", "v3", "lib", "v2src_heltec")
fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    fails += 0 if c else 1


r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "gen_heltec_v2src.py"), "--verifica"], capture_output=True, text=True)
check(r.returncode == 0, "radio_lora.cpp della Heltec e' aggiornato rispetto alla v2 (" + r.stdout.strip() + ")")
mine = open(os.path.join(LIB, "radio_lora.cpp")).read()
orig = open(os.path.join(ROOT, "third_party", "VoLoRa-v2", "src", "radio_lora.cpp")).read()
tolto = "\n".join(l for l in mine.split("\n") if "VL3-HELTEC" not in l and not l.startswith("// COPIA") and not l.startswith("// Heltec WiFi LoRa 32 V3, che il reset"))
check(tolto == orig.rstrip("\n") or tolto.rstrip("\n") == orig.rstrip("\n"), "tolte le righe VL3-HELTEC il file e' identico a quello della v2")
for f in ["audio_io.cpp", "audio_io.h", "codec2_adapter.cpp", "codec2_adapter.h", "radio_lora.h", "user_config.h"]:
    p = os.path.join(LIB, f)
    check(os.path.islink(p) and os.path.exists(p), f"{f}: collegamento al file della v2 funzionante")
# pin: nessun conflitto
h = open(os.path.join(LIB, "board_pins_heltec_v3.h")).read()
pins = {m.group(1): int(m.group(2)) for m in re.finditer(r"constexpr int (k\w+) = (-?\d+);", h)}
audio = {k: v for k, v in pins.items() if k in ("kI2sBclk", "kI2sWs", "kMicData", "kAmpData", "kAmpShutdown")}
check(len(audio) == 5 and len(set(audio.values())) == 5, f"cinque pin audio diversi fra loro: {audio}")
altri = {k: v for k, v in pins.items() if k not in audio and v >= 0 and not k.startswith("kLink")}
check(not (set(audio.values()) & set(altri.values())), f"nessun pin audio coincide con radio, OLED, batteria, tasti o LED: {sorted(altri.items())}")
board = open(os.path.join(ROOT, "firmware", "v3", "src", "board.h")).read()
heltec = board[board.index("#if defined(BOARD_HELTEC_V3)"):board.index("#else", board.index("#if defined(BOARD_HELTEC_V3)"))]
v3 = {int(x) for x in re.findall(r"constexpr int k\w+ = (\d+);", heltec)}
check(not (set(audio.values()) & v3), f"i pin audio non coincidono con quelli del guscio V3 della Heltec ({sorted(v3)})")
for k in ("kRadioSclk", "kRadioMiso", "kRadioMosi", "kRadioCs", "kRadioRst", "kRadioDio1", "kRadioBusy", "kOledSda", "kOledScl"):
    m = re.search(rf"constexpr int {k} = (\d+);", heltec)
    check(m and int(m.group(1)) == pins[k], f"{k}: uguale nel guscio V3 e nella mappa della voce ({pins[k]})")
# i nomi che usano i file della v2
for f in ["audio_io.cpp", "radio_lora.cpp"]:
    src = open(os.path.join(ROOT, "third_party", "VoLoRa-v2", "src", f)).read()
    usati = set(re.findall(r"pins::(k\w+)", src))
    check(usati <= set(pins) | {"kPttHasInternalPullup"}, f"{f}: tutti i pin che usa sono definiti ({sorted(usati - set(pins))})")
sys.exit(1 if fails else 0)
