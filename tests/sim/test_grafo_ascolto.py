#!/usr/bin/env python3
"""Grafo di ascolto (tools/grafo_ascolto.py, tools/sim_grafo.py): python3 -I tests/sim/test_grafo_ascolto.py"""
import os
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import frame_mesh as fm  # noqa: E402
import grafo_ascolto as ga  # noqa: E402
import protocollo_immagini as pi  # noqa: E402
import sim_grafo as sg  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


oid = fm.object_id("IU5HJU", 7)
# ---- frame GRAFO
fr = fm.enc_grafo(oid, 1, [(0, -118, -7), (2, -125, -12), (fm.GRAFO_SENDER, -110, -3)])
d = fm.decode(fr)
check(len(fr) == 2 + 4 + 3 * 3 and d["nome"] == "GRAFO" and d["rev"] == 1 and d["entries"] == [(0, -118, -7), (2, -125, -12), (254, -110, -3)], "GRAFO: 4 + 3n byte, voci (posizione, RSSI, SNR)")
check(fm.decode(fr[:-1]) is None and fm.decode(fr + b"\0") is None, "GRAFO troncata o con byte in piu': scartata")
check(fm.SUB["GRAFO"] == 11 and fm.GRAFO_SENDER == 254 and fm.GRAFO_DEST == 255, "sottotipo 14/11, posizioni riservate 254 (mittente) e 255 (destinatario)")
try:
    fm.enc_grafo(oid, 0, [(i, -100, 0) for i in range(67)])
    check(False, "oltre 66 voci rifiutato")
except ValueError:
    check(True, "oltre 66 voci rifiutato")

S, D = ga.Graph.SENDER, ga.Graph.DEST
SENS = pi.sensitivity_dbm(9)


def grafo(m, margin, cross=None):
    g = ga.Graph(m)
    for j in range(m):
        g.set_margin(j, S, margin, 9)
        g.set_margin(D, j, margin, 9)
    for (a, b), mg in (cross or {}).items():       # a sente b con margine mg
        g.set_margin(a, b, mg, 9)
    return g


# ---- dal frame al grafo
g = grafo(2, 8.0, {(0, 1): 2.0})
frames = {0: g.to_frame(0, oid), 1: g.to_frame(1, oid), D: g.to_frame(D, oid)}
g2 = ga.Graph.from_frames(2, frames)
near = lambda x, y: x is not None and y is not None and abs(x - y) <= 0.5      # l'RSSI nella GRAFO e' un intero a 8 bit
check(near(g2.get(0, S), g.get(0, S)) and near(g2.get(0, 1), g.get(0, 1)) and g2.get(1, 0) is None and near(g2.get(D, 0), g.get(D, 0)), "il grafo ricostruito dalle GRAFO e' quello misurato (a meno dell'arrotondamento a 1 dB)")
check(ga.Graph.from_frames(2, {0: fm.enc_grafo(oid, 0, [])}).get(0, 1) is None, "voce assente = BEACON non decodificato")
gr = ga.Graph(1)
gr.set_margin(0, S, 8.0, 9)                    # RSSI = -124 dBm; a R10 si sente fino a -137 dBm: l'RSSI a 8 bit (fondo scala -128) non basta, l'SNR si
gr.set_margin(0, D, -3.0, 10)                  # -3 dB sotto la sensibilita' di R10: RSSI -140 dBm, fuori dall'RSSI a 8 bit
d1 = fm.decode(gr.to_frame(0, oid))
check(any(e[0] == fm.GRAFO_SENDER and e[1] == -124 for e in d1["entries"]), "RSSI informativo nella GRAFO (-124 dBm)")

# ---- regola di copertura (soglia del mittente meno 6 dB)
gc = grafo(2, 8.0, {(0, 1): 2.0})              # il ripetitore 1 e' sentito da 0 a +2 dB, il mittente a +8: differenza 6 esatti: non copre
check(not ga.covers(gc, 1, 0), "incrocio a esattamente 6 dB sotto il mittente: non copre")
gc = grafo(2, 8.0, {(0, 1): 2.1})
check(ga.covers(gc, 1, 0), "incrocio a 5,9 dB sotto il mittente: copre")
check(not ga.covers(grafo(2, 8.0), 1, 0), "ripetitori che non si sentono: non coprono")

# ---- decisioni
d = ga.decidi(grafo(3, 8.0), [9, 10])
check(d["mode"] == fm.MODE_PINGPONG and sorted(d["groups"].values()) == [0, 0, 1] and d["admit"] == [0, 1, 2], "3 ripetitori separati: ping-pong, gruppi 2 e 1 (%s)" % d["reason"])
d = ga.decidi(grafo(4, 8.0), [9, 10])
check(d["mode"] == fm.MODE_PINGPONG and sorted(d["groups"].values()) == [0, 0, 1, 1], "4 ripetitori separati: ping-pong, due gruppi da 2")
d = ga.decidi(grafo(4, 8.0, {(0, 1): 6.0, (1, 0): 6.0}), [9])
check(d["mode"] == fm.MODE_PINGPONG and d["groups"][0] == d["groups"][1] and d["groups"][2] != d["groups"][0] and d["groups"][3] != d["groups"][0], "0 e 1 si coprono: stanno nello stesso gruppo, 2 e 3 nell'altro (%s)" % d["groups"])
cover_all = {(a, b): 6.0 for a in range(3) for b in range(3) if a != b}
d = ga.decidi(grafo(3, 8.0, cover_all), [9])
check(d["mode"] == fm.MODE_TWO_PHASE and "si coprono" in d["reason"], "3 ripetitori che si coprono tutti: due fasi (%s)" % d["reason"])
d = ga.decidi(grafo(2, 8.0), [9])
check(d["mode"] == fm.MODE_TWO_PHASE and "meno di 3" in d["reason"], "2 ripetitori: due fasi anche se separati (%s)" % d["reason"])
g5 = grafo(4, 8.0)
g5.set_margin(3, S, 4.0, 9)                                       # il ripetitore 3 sente il mittente solo a 4 dB: sotto i 6 dB della catena, sopra i 3 della riserva
d = ga.decidi(g5, [9])
check(d["admit"] == [0, 1, 2] and d["reserve"] == [3], "un ripetitore con 4 dB: riserva, non ammesso")
g6 = grafo(3, 8.0)
g6.set_margin(D, 0, 2.0, 9)
d = ga.decidi(g6, [9])
check(d["admit"] == [1, 2] and d["mode"] == fm.MODE_TWO_PHASE, "un ripetitore sentito dal destinatario a 2 dB: escluso (restano 2: due fasi)")
d = ga.decidi(grafo(3, 3.5), [9, 10, 6])
check(d["rung"] == 10, "con 3,5 dB a R9 il primo gradino che da 6 dB fra [R9, R10, R6] e' R10 (R%s)" % d["rung"])
d = ga.decidi(grafo(3, 12.0), [9, 6, 5])
check(d["rung"] == 9, "con 12 dB a R9: R6 e R5 non danno 6 dB, resta R9 (R%s)" % d["rung"])
d = ga.decidi(grafo(1, 8.0), [9])
check(d["rung"] is None and d["mode"] == fm.MODE_TWO_PHASE, "un solo ripetitore: nessun gruppo")
check(10 < ga.costo_ascolto(4) < 25 and ga.costo_ascolto(2) < ga.costo_ascolto(4), "il giro di ascolto con 4 ripetitori costa %.1f s a R10" % ga.costo_ascolto(4))

# ---- simulatore: adattivo contro ingenuo
def med(nome, pv, trials=12, m=4):
    out = []
    for sd in range(trials):
        cross = sg.scenario(m, pv, 6.0, sd + 10)
        r = sg.run_strategia(nome, m, 6.0, cross, 5000, sd + 1)
        out.append(r[0])
    ok = [x for x in out if x is not None]
    return statistics.median(ok), len(ok) / trials


a0, ok0 = med("adattivo", 0.0)
n0, _ = med("ingenuo", 0.0)
f0, _ = med("due fasi", 0.0)
check(ok0 == 1.0 and a0 < 0.7 * f0 and a0 > n0, "ripetitori separati: l'adattivo (%.0f s, con il giro di ascolto) batte le due fasi (%.0f s) e costa solo l'ascolto rispetto all'ingenuo (%.0f s)" % (a0, f0, n0))
a4, ok4 = med("adattivo", 0.4)
n4, _ = med("ingenuo", 0.4)
check(ok4 == 1.0 and a4 < n4, "40 %% di coppie vicine: l'adattivo (%.0f s) e' piu' veloce dell'ingenuo (%.0f s)" % (a4, n4))
a1, ok1 = med("adattivo", 1.0)
f1, _ = med("due fasi", 1.0)
check(ok1 == 1.0 and a1 < 1.4 * f1, "tutte le coppie vicine: l'adattivo sceglie le due fasi (%.0f s contro %.0f s, circa l'ascolto in piu')" % (a1, f1))

print("FALLITE: %d" % fails if fails else "tutte le prove passate")
sys.exit(1 if fails else 0)
