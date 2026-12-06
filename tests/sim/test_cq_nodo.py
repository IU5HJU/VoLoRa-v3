"""CQ di immagini con il nodo alleato (tools/sim_cq_nodo.py, 06/12/2026): il nodo ripete i mancanti, non conserva nulla, tace quando non ha niente da dare; via nodo conviene se il mittente e' in posizione scarsa.
Modello astratto, nessuna misura su schede.   python3 -I tests/sim/test_cq_nodo.py"""
import os
import random
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import sim_cq_nodo as sc  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    fails += 0 if c else 1


def runs(build, node, via=False, lvl_an=-85.0, n=60, rule="livelli"):
    out = []
    for sd in range(1, n + 1):
        st = build(random.Random(sd * 7919))
        out.append(sc.run_via_node(st, lvl_an, seed=sd) if via else sc.run_cq(st, node=node, seed=sd, rule=rule))
    return out


def strong(r, n=3):
    return [sc.Sta("B%d" % i, r.uniform(-100, -90), r.uniform(-95, -85)) for i in range(n)]


allgood = lambda r: strong(r, 4)
hidden = lambda r: strong(r) + [sc.Sta("NAS", -150.0, -100.0)]
weak = lambda r: strong(r) + [sc.Sta("DEB", -122.0, -100.0)]
leave = lambda r: strong(r) + [sc.Sta("USC", -105.0, -100.0, drift_a=-40.0, drift_n=-40.0)]
poor = lambda r: [sc.Sta("B%d" % i, r.uniform(-133, -129), r.uniform(-95, -85)) for i in range(4)]
node = dict(lvl_an=-85.0)

a = sc.summarize(runs(allgood, None))
b = sc.summarize(runs(allgood, node))
check(a["all"] == 1.0 and b["all"] == 1.0, "4 mobili forti: tutte servite con e senza nodo")
check(b["n_air"] < 5.0, "il nodo, se nessuno ha bisogno, trasmette quasi nulla (%.1f s)" % b["n_air"])
check(b["tail"] == 0.0 and a["tail"] == 0.0, "nessuna trasmissione dopo l'ultimo STATUS (canale libero)")

h0 = sc.summarize(runs(hidden, None))
h1 = sc.summarize(runs(hidden, node))
check(h0["all"] == 0.0 and h0["served"] < 4.0, "la mobile nascosta senza nodo non riceve (%.2f/4)" % h0["served"])
check(h1["all"] == 1.0, "con il nodo che ripete i mancanti la nascosta riceve")

w0 = sc.summarize(runs(weak, None))
w1 = sc.summarize(runs(weak, node))
check(w1["time"] <= w0["time"], "con una mobile debole il nodo non allunga i tempi (%.0f s contro %.0f s)" % (w1["time"], w0["time"]))

l0 = sc.summarize(runs(leave, None))
l1 = sc.summarize(runs(leave, node))
check(l0["served"] == 3.0 and l1["served"] == 3.0 and l1["exited"] >= 0.99, "una mobile che esce di copertura esce dal gruppo e le altre ricevono")
check(l1["time"] < 120.0, "l'uscita non blocca l'invio oltre le 3 finestre di attesa (%.0f s)" % l1["time"])

# la regola realizzabile nel firmware (CqAlly: pezzi che mancano ancora dopo la finestra del mittente, e tutti quelli di chi non sente il mittente)
for nm, bld in (("nascosta", hidden), ("debole", weak), ("tutte forti", allgood), ("esce di copertura", leave)):
    z = sc.summarize(runs(bld, node, rule="persistenti"))
    ref = sc.summarize(runs(bld, None))
    check(z["served"] >= ref["served"] and z["tail"] == 0.0, "regola dei pezzi persistenti, %s: serve almeno quanto senza nodo (%.2f contro %.2f) e non trasmette dopo la fine" % (nm, z["served"], ref["served"]))
z = sc.summarize(runs(hidden, node, rule="persistenti"))
check(z["all"] == 1.0, "regola dei pezzi persistenti: la nascosta riceve sempre")
z = sc.summarize(runs(allgood, node, rule="persistenti"))
check(z["n_air"] < 5.0, "regola dei pezzi persistenti: con mobili forti il nodo trasmette quasi nulla (%.1f s)" % z["n_air"])
d = sc.summarize(runs(poor, None))
v = sc.summarize(runs(poor, None, via=True, lvl_an=-88.0))
check(v["all"] == 1.0 and v["time"] < d["time"], "mittente in posizione scarsa: via nodo e' piu' rapido del CQ diretto (%.0f s contro %.0f s)" % (v["time"], d["time"]))
check(all(r["rung"] is not None for r in runs(poor, None, via=True, lvl_an=-88.0, n=10)), "via nodo: il tratto dal nodo ha un gradino")
r1 = sc.run_cq(hidden(random.Random(5)), node=node, seed=3)
r2 = sc.run_cq(hidden(random.Random(5)), node=node, seed=3)
check(r1 == r2, "a parita' di seme il risultato e' identico")
print("FALLITI: %d" % fails if fails else "TUTTO OK")
sys.exit(1 if fails else 0)
