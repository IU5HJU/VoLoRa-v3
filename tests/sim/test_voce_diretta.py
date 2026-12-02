#!/usr/bin/env python3
"""Voce diretta fra due mobili V3 (tools/voce_diretta.py, frame VOCE 14/13 di tools/frame_mesh.py)."""
import os
import statistics
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import frame_mesh as fm  # noqa: E402
import voce_diretta as vd  # noqa: E402

fails = 0


def check(c, msg):
    global fails
    print(("ok: " if c else "FALLITO: ") + msg)
    if not c:
        fails += 1


# frame VOCE
for mode, n in ((0, 192), (1, 72), (2, 42)):
    b = fm.enc_voce(mode, 7, bytes(range(n)) if n <= 256 else bytes(n))
    d = fm.decode(b)
    check(d["nome"] == "VOCE" and d["mode"] == mode and d["seq"] == 7 and not d["start"] and d["payload"] == bytes(range(n)) and len(b) == vd.frame_len(mode), "VOCE senza START, modo %d: %d byte" % (mode, len(b)))
b = fm.enc_voce(2, 0, bytes(42), start=True, last=False, call="IU5HJU", pos={"loc": "JN53ml"}, rssi=-120, snr=-5, loss_pct=12, proposed=1, heard=17)
d = fm.decode(b)
check(len(b) == vd.frame_len(2, True) and d["start"] and d["call"] == "IU5HJU" and d["pos"] == {"loc": "JN53ml"} and (d["rssi"], d["snr"], d["loss_pct"], d["proposed"], d["heard"]) == (-120, -5, 12, 1, 17), "VOCE con START: nominativo, posizione e rapporto (+18 byte)")
check(fm.decode(fm.enc_voce(0, 255, b"x" * 10, last=True))["last"], "flag di ultimo pacchetto")
for bad in (dict(mode=8, seq=0), dict(mode=0, seq=256), dict(mode=0, seq=0, start=True)):
    try:
        fm.enc_voce(bad.pop("mode"), bad.pop("seq"), b"", **bad)
        check(False, "VOCE accetta %r" % bad)
    except ValueError:
        pass
check(fm.decode(b[:10]) is None and fm.decode(bytes(b[:2]) + bytes([0xE0, 0])) is None, "VOCE troncato o con bit riservati: scartato")
check(fm.decode(fm.enc_voce(0, 0, b"")[:3]) is None, "frame VOCE senza sequenza scartato")
# scala dei modi
check(vd.occupancy(0) < 0.4 and all(vd.occupancy(m[0]) < 0.9 for m in vd.MODI), "occupazione sotto il 90 % per tutti i modi (3200 circa un terzo)")
check(vd.best_mode(-100) == 0 and vd.best_mode(-118) == 1 and vd.best_mode(-122) == 2 and vd.best_mode(-125) == 2 and vd.best_mode(-127.5) is None, "scelta del modo dal livello (margine 6 dB, 3 dB per il piu' robusto)")
check(vd.propose(0, -100, 30.0, 0) == (1, 0) and vd.propose(2, -100, 30.0, 0) == (2, 0), "perdita oltre il 20 %: un modo piu' robusto, fermo al piu' robusto")
mo, g = vd.propose(2, -100, 0.0, 0)
mo, g = vd.propose(2, -100, 0.0, g)
check(mo == 1 and g == 0, "due over buoni di fila e margine: sale di un modo")
# estensione del 03/12/2026: modo S, alte prestazioni, alta qualita' (G.711 a R1/R0), gruppo, 2,4 GHz spento
check(len(vd.MODI) == 5 and all(m[0] < 8 for m in vd.MODI), "5 modi nel campo del modo a 3 bit")
check(all(len(fm.enc_voce(m[0], 1, bytes(m[4]))) == vd.frame_len(m[0]) for m in vd.MODI), "lunghezza dei frame VOCE = frame_len per tutti i modi (anche G.711)")
check(all(vd.frame_len(m[0], True) <= 255 for m in vd.MODI), "ogni frame VOCE (anche con START) sta nei 255 byte")
check(abs(vd.occupancy(4) - 0.45) < 0.03 and abs(vd.occupancy(3) - 0.68) < 0.03, "G.711: occupazione 45 % a R0 e 68 % a R1 (frame da 224 byte ogni 28 ms)")
check(vd.PERIODO_S[3] * 8000 == 224 and vd.MODI[3][2] == 64000, "224 byte ogni 28 ms sono 64 kbit/s")
check(vd.best_mode(-60, "S") == 0 and vd.best_mode(-120, "S") == 0, "profilo S (diretta standard): sempre 3200 a R5, nessuna scelta")
check(vd.best_mode(-60, "ALTA") == 4 and vd.best_mode(-60, "ALTE") == 0, "con molto margine l'alta qualita' sceglie G.711 a R0, la alte prestazioni resta a 3200")
check(vd.best_mode(-96.5, "ALTA") == 3 and vd.best_mode(-100, "ALTA") == 0, "scala ALTA: G.711 a R1, poi i modi Codec2")
check(vd.best_mode(-118, "ALTA") == 1 and vd.best_mode(-125, "ALTA") == 2 and vd.best_mode(-127.5, "ALTA") is None, "sotto l'ottima portata l'alta qualita' si comporta come la alte prestazioni")
check(vd.group_mode([-60, -90, -118], "ALTA") == 1 and vd.group_mode([-60, -70], "ALTA") == 4, "gruppo: decide la stazione piu' debole")
check(vd.propose(4, -60, 30.0, 0, "ALTA") == (3, 0) and vd.propose(3, -60, 30.0, 0, "ALTA") == (0, 0), "perdita alta: da G.711 R0 a R1 a Codec2")
check(vd.propose(0, -60, 0.0, 1, "ALTA") == (3, 0), "dal 3200 si risale a G.711 con margine")
check(vd.propose(0, -60, 0.0, 1, "ALTE")[0] == 0, "in alte prestazioni G.711 non c'e'")
check(vd.MODO_24GHZ_ATTIVO is False, "2,4 GHz nella scala ma spento fino alle misure")
# portata (calibrazione di sim_voce_portata): l'alta qualita' funziona solo vicino
near = [o["usable"] for sd in range(1, 6) for o in vd.conversation(200, 24, sd, True, profilo="ALTA")]
check(sum(near) == len(near) and {o["mode"] for o in vd.conversation(200, 24, 1, True, profilo="ALTA")} == {4}, "a 200 m l'alta qualita' sta su G.711 a R0 senza perdite")
far = vd.conversation(1000, 24, 1, True, profilo="ALTA")
check(all(o["mode"] in (0, 1, 2) for o in far) and all(o["usable"] for o in far), "a 1 km l'alta qualita' e' scesa al Codec2 e regge")
check(vd.propose(2, -127, 0.0, 5)[0] == 2, "senza margine al modo piu' veloce non sale")
# negoziazione
for probes, lo, hi in ((0, 4.0, 9.0), (3, 11.0, 16.0), (8, 21.0, 26.0)):
    ts = [vd.negotiation_timeline(10.0, s, probes=probes)["totale"] for s in range(1, 11)]
    check(lo <= statistics.median(ts) <= hi, "negoziazione con %d PROBE: %.1f s (atteso %g-%g s)" % (probes, statistics.median(ts), lo, hi))
r = vd.negotiation_timeline(10.0, 1)
check(vd.PROBES == 3 and 11.0 <= r["totale"] <= 16.0, "di base la negoziazione usa 3 PROBE: %.1f s (scelta del 03/12/2026)" % r["totale"])
check(r["ok"] and [e[1] for e in r["eventi"]][0] == "CERCO" and [e[1] for e in r["eventi"]][-1] == "COLLEGATI" and "TROVATO" in [e[1] for e in r["eventi"]], "fasi dello schermo: CERCO, TROVATO, MISURO, SCELGO, COLLEGATI")
check(all(r["eventi"][i][0] <= r["eventi"][i + 1][0] for i in range(len(r["eventi"]) - 1)), "i tempi delle fasi crescono")
nr = vd.negotiation_timeline(-30.0, 1)
check(not nr["ok"] and nr["motivo"] == "nessuna risposta" and nr["totale"] <= vd.HELLO_TIMEOUT_S + 0.5, "nessuna risposta: si arrende entro 25 s")
# conversazione
for f in (0.6, 1.0, 1.4, 1.8):
    fx = sum(o["usable"] for s in range(1, 9) for o in vd.conversation(2000 * f, 24, s, adaptive=False)) / (24 * 8)
    ad = sum(o["usable"] for s in range(1, 9) for o in vd.conversation(2000 * f, 24, s, adaptive=True)) / (24 * 8)
    check(ad >= fx - 0.02, "%.1fx la portata V2: adattivo %.0f %% >= V2 fissa %.0f %% di over usabili" % (f, 100 * ad, 100 * fx))
    if f >= 1.4:
        check(ad > 0.9 and fx < 0.2, "oltre la portata della V2 il modo adattivo regge (%.0f %%) e la V2 no (%.0f %%)" % (100 * ad, 100 * fx))
close = vd.conversation(1000, 24, 1, adaptive=True)
check(all(o["mode"] == 0 for o in close), "vicino resta il 3200 (come la V2)")
chg = [sum(1 for a, b in zip(c, c[1:]) if a["mode"] != b["mode"]) for c in (vd.conversation(2000 * f, 24, s, adaptive=True) for f in (1.0, 1.4, 1.8) for s in range(1, 6))]
check(max(chg) <= 6 and statistics.mean(chg) <= 3, "il modo non ondeggia: cambi per conversazione max %d, media %.1f" % (max(chg), statistics.mean(chg)))
print("tutte le prove passate" if not fails else "%d prove fallite" % fails)
sys.exit(1 if fails else 0)
