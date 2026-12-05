#!/usr/bin/env python3
"""Genera firmware/v3/lib/v2src_heltec/radio_lora.cpp: la radio della voce V2 (third_party/VoLoRa-v2/src/radio_lora.cpp, submodule in sola lettura) con UNA aggiunta per la Heltec WiFi LoRa 32 V3:
dopo ogni begin()/beginFSK() dell'SX1262 si rimette DIO2 come comando dell'interruttore d'antenna (il reset del chip lo cancella). Il resto del file e' identico.
   python3 tools/gen_heltec_v2src.py           scrive il file
   python3 tools/gen_heltec_v2src.py --verifica   controlla che quello nel repository sia aggiornato (usato dalla prova)"""
import os
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SRC = os.path.join(ROOT, "third_party", "VoLoRa-v2", "src", "radio_lora.cpp")
DST = os.path.join(ROOT, "firmware", "v3", "lib", "v2src_heltec", "radio_lora.cpp")
HEAD = "// COPIA di third_party/VoLoRa-v2/src/radio_lora.cpp generata da tools/gen_heltec_v2src.py: l'unica differenza sono le righe segnate VL3-HELTEC (DIO2 comanda l'interruttore d'antenna dell'SX1262 della\n// Heltec WiFi LoRa 32 V3, che il reset del chip cancella a ogni begin). NON modificare a mano: si rigenera. Mai provata su una scheda.\n"
ADD1 = "#if defined(VL3_DIO2_RF_SWITCH)  // VL3-HELTEC\n  if (state == RADIOLIB_ERR_NONE) radio_->setDio2AsRfSwitch(true);  // VL3-HELTEC\n#endif  // VL3-HELTEC\n"


def genera():
    s = open(SRC).read()
    a = "  );\n  if (state != RADIOLIB_ERR_NONE) {\n    lastError_ = state;\n    return false;\n  }\n  rxMhz_ = settings_.freqMhz();"
    assert s.count(a) == 1, "initLora cambiata nella v2"
    s = s.replace(a, "  );\n" + ADD1 + a[len("  );\n"):], 1)
    b = "#endif\n  if (state == RADIOLIB_ERR_NONE) {\n    uint8_t unused = 0;"
    assert s.count(b) == 1, "fskBegin cambiata nella v2"
    s = s.replace(b, "#endif\n" + ADD1 + b[len("#endif\n"):], 1)
    return HEAD + s


if __name__ == "__main__":
    out = genera()
    if "--verifica" in sys.argv:
        ok = os.path.exists(DST) and open(DST).read() == out
        print("ok: radio_lora.cpp della Heltec aggiornato" if ok else "FALLITO: radio_lora.cpp della Heltec da rigenerare (python3 tools/gen_heltec_v2src.py)")
        sys.exit(0 if ok else 1)
    open(DST, "w").write(out)
    print("scritto", DST)
