#!/usr/bin/env python3
"""Livello ricevuto stimato da RSSI e SNR (1/12/2026): l'RSSI a 8 bit dei frame si ferma a -128 dBm, sotto si usa l'SNR. python3 -I tests/sim/test_livello.py"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import frame_mesh as fm  # noqa: E402
import img_frames as ifr  # noqa: E402
import img_proto as ip  # noqa: E402
import protocollo_immagini as pi  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


# ---- la saturazione dei frame
st = ifr.decode(ifr.enc_status(1, 0, 0, -140.0, -17.0, 0, 0))
check(st["rssi"] == -128 and st["snr"] == -17, "STATUS: un RSSI di -140 dBm si ferma a -128 nel frame, l'SNR (-17 dB) passa intero")
hr = ifr.decode(ifr.enc_hello(1, "IU5HJU", "SX1278", 0x7FFF, 255, 100, reply=True, rssi=-136.0, snr=-14.0))
check(hr["rssi"] == -128 and hr["snr"] == -14, "risposta all'HELLO: lo stesso")

# ---- il livello stimato
nf10 = pi.noise_floor_dbm(10)
check(abs(nf10 - (-117.03)) < 0.01, "rumore di fondo a R10 (125 kHz, NF 6 dB): %.2f dBm" % nf10)
check(pi.level_dbm(-100, 5, 6) == -100 and pi.level_dbm(-126, -2, 9) == -126, "RSSI sopra -127 dBm: si usa l'RSSI")
check(abs(pi.level_dbm(-128, -17, 10) - (-17 + nf10)) < 1e-9, "RSSI al fondo scala: livello = SNR + rumore di fondo (%.1f dBm)" % pi.level_dbm(-128, -17, 10))
check(abs(pi.level_dbm(-128, -17, 10) - (-134.03)) < 0.01, "SNR -17 dB a R10: -134,0 dBm, non -128")
check(abs(pi.level_dbm(-128, -20, 14) - (-20 + pi.noise_floor_dbm(14))) < 1e-9 and abs(pi.level_dbm(-128, -20, 14) - (-149.1)) < 0.1, "a R14 (7,8 kHz) l'SNR -20 dB vale -149,1 dBm: la sensibilita' del gradino (RSSI a 8 bit: -128)")
# coerenza: un livello vero passato per i frame ritorna uguale (a meno dell'arrotondamento a 1 dB)
for rid in (5, 9, 10, 11, 12, 14):
    for true in (-150.0, -140.0, -135.0, -130.0, -125.0, -110.0):
        snr = true - pi.noise_floor_dbm(rid)
        if snr < -20 or snr > 20:
            continue
        d = ifr.decode(ifr.enc_hello(1, "IU5HJU", "SX1278", 0x7FFF, 255, 100, reply=True, rssi=true, snr=snr))
        est = pi.level_dbm(d["rssi"], d["snr"], rid)
        assert abs(est - true) <= 1.0, (rid, true, est)
check(True, "dal livello vero ai frame e ritorno: errore al massimo 1 dB a R5, R9-R12 e R14 (dove l'SNR e' nel campo -20/+20 dB)")

# ---- l'effetto sulla scelta del gradino
allowed = [9, 10, 11]
old = ip.Sender.predicted_best(-128.0, allowed, ip.MARGIN_UP_DB)                       # RSSI saturato: sembra avere 9 dB a R10
new = ip.Sender.predicted_best(pi.level_dbm(-128, -17, 10), allowed, ip.MARGIN_UP_DB)  # livello vero -134 dBm
check(old == 10 and new == 11, "con un segnale vero di -134 dBm: l'RSSI saturato sceglierebbe R10 (9 dB di margine apparenti), il livello stimato sceglie R11 (R%d contro R%d)" % (old, new))

# ---- GRAFO: l'SNR vale come il livello
check(fm.enc_grafo(1, 0, [(0, -128, -17)]) is not None, "GRAFO con RSSI al fondo scala e SNR -17: valida")

print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
