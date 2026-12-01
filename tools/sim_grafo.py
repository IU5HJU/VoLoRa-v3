#!/usr/bin/env python3
"""Studio (1/12/2026): il grafo di ascolto decide la modalita' del GRUPPO (ping-pong o due fasi) e i gruppi dei ripetitori. Confronta, sugli stessi scenari:
  adattivo : giro di ascolto a slot (BEACON + GRAFO, costo incluso), decisione dal grafo (tools/grafo_ascolto.py): ping-pong con i gruppi senza coperture fra loro, oppure due fasi;
  ingenuo  : nessun ascolto, ping-pong con i gruppi pari/dispari (se due ripetitori si coprono ci si accorge dalle HAVE e si passa alle due fasi dopo due finestre cattive);
  due fasi : sempre le due fasi.
Scenario: m ripetitori con lo stesso margine verso mittente e destinatario; ogni coppia e' 'vicina' (si sentono a un livello vicino a quello del mittente) con probabilita' p_vicina.
STUDIO: modello semplice, nessuna misura. Uso: python3 tools/sim_grafo.py"""
import os
import random
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import frame_mesh as fm  # noqa: E402
import grafo_ascolto as ga  # noqa: E402
import protocollo_immagini as pi  # noqa: E402
import sim_ripetitori as sr  # noqa: E402

RUNG = sr.RUNG
SENS = pi.sensitivity_dbm(RUNG)


def scenario(m, p_vicina, margin, seed):
    """Matrice dei margini fra ripetitori: margin_ba[b][a] = margine con cui a sente b. Coppia vicina: livello fra margin-3 e margin+3 dB; lontana: 15 dB sotto la sensibilita'."""
    rng = random.Random(seed)
    cross = [[None] * m for _ in range(m)]
    for a in range(m):
        for b in range(a + 1, m):
            v = rng.uniform(margin - 3.0, margin + 3.0) if rng.random() < p_vicina else -15.0
            cross[a][b] = cross[b][a] = v
    return cross


def grafo_vero(m, margin, cross):
    """Il grafo che il giro di ascolto misurerebbe (RSSI assoluti, senza rumore): S e D sentono i ripetitori e viceversa al margine dato; fra ripetitori i margini dello scenario."""
    g = ga.Graph(m)
    for j in range(m):
        g.set_margin(j, ga.Graph.SENDER, margin, RUNG)
        g.set_margin(ga.Graph.DEST, j, margin, RUNG)
        for b in range(m):
            if b != j and cross[b][j] > -5.0:           # sotto -5 dB di margine il BEACON a R10 non si sente (l'SNR di decodifica a SF12 e' -20 dB)
                g.set_margin(j, b, cross[b][j], RUNG)
    return g


def run_strategia(nome, m, margin, cross, size, seed):
    if nome == "due fasi":
        c = sr.Ctx(m, margin, margin, None, size, seed)
        return sr.due_fasi(c, True)
    c = sr.Ctx(m, margin, margin, None, size, seed)
    c.cross_m = cross
    if nome == "ingenuo":
        c.overlap = True
        c.start_cost = 0.0
        c.relisten_s = ga.costo_ascolto(m)
        t, fr = sr.ping_pong(c)
        return t, fr, c.fallbacks
    g = grafo_vero(m, margin, cross)
    d = ga.decidi(g, [RUNG])
    cost = ga.costo_ascolto(m)
    if d["mode"] == fm.MODE_PINGPONG:
        c.groups = [d["groups"].get(j, j % 2) for j in range(m)]
        c.overlap = True
        c.start_cost = cost
        c.relisten_s = cost
        t, fr = sr.ping_pong(c)
        return t, fr, c.fallbacks, d["mode"]
    c2 = sr.Ctx(m, margin, margin, None, size, seed)
    t, fr = sr.due_fasi(c2, True)
    return (t + cost if t is not None else None), fr, 0, d["mode"]


def table(size=5000, trials=30, m=4, margin=6.0):
    print("Grafo di ascolto: %d ripetitori, margini %.0f dB, R%d, oggetto %d B, %d scenari per caso; tempo mediano e (completati)\n" % (m, margin, RUNG, size, trials))
    print("%-34s %-28s %-28s %-24s %s" % ("coppie vicine (probabilita')", "adattivo (ascolto + decisione)", "ingenuo (pari/dispari)", "due fasi", "ping-pong scelto"))
    for pv in (0.0, 0.2, 0.4, 0.7, 1.0):
        res = {"adattivo": [], "ingenuo": [], "due fasi": []}
        pp = 0
        for sd in range(trials):
            cross = scenario(m, pv, margin, sd + 10)
            for nome, key in (("adattivo", "adattivo"), ("ingenuo", "ingenuo"), ("due fasi", "due fasi")):
                r = run_strategia(nome, m, margin, cross, size, sd + 1)
                res[key].append(r)
                if nome == "adattivo" and len(r) > 3 and r[3] == fm.MODE_PINGPONG:
                    pp += 1
        def cell(rr):
            ok = [x[0] for x in rr if x[0] is not None]
            return "%s (%d/%d)" % (pi.fmt_time(statistics.median(ok)) if ok else "-", len(ok), len(rr))
        print("%-34s %-28s %-28s %-24s %d/%d" % ("%.0f %%" % (100 * pv), cell(res["adattivo"]), cell(res["ingenuo"]), cell(res["due fasi"]), pp, trials))
    print()


if __name__ == "__main__":
    table()
