"""Percorso completo di un oggetto fra due mobili e due nodi (tools/sim_percorso.py, 06/12/2026, Road12): ritentativi a scalare fino a uno ogni 24 ore, consegna, scadenza di 7 giorni, conferma.
Modello astratto: nessuna misura su schede.   python3 -I tests/sim/test_percorso.py"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import sim_percorso as sp  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    fails += 0 if c else 1


h = sp.EXPIRY_S
gaps = []
it = sp.attempt_gaps(True)
for _ in range(40):
    gaps.append(next(it))
check(gaps[:5] == [600.0] * 5, "i primi tentativi sono ogni 10 minuti")
check(all(b >= a for a, b in zip(gaps, gaps[1:])), "gli intervalli non diminuiscono mai")
check(max(gaps) == sp.DAY and gaps[-1] == sp.DAY, "gli intervalli arrivano a uno ogni 24 ore e li' restano")
check(gaps[5:11] == [1200.0, 2400.0, 4800.0, 9600.0, 19200.0, 38400.0], "poi 20, 40, 80, 160, 320, 640 minuti")
ts = sp.attempt_times(h, True)
check(len(ts) == 18, "in 7 giorni a scalare i tentativi a calendario sono 18 (%d)" % len(ts))
check(len(sp.attempt_times(h, False)) > 1000, "ogni 10 minuti sarebbero oltre mille")

s = sp.summarize(sp.Config(), n=100)
check(s["delivered"] == 1.0 and s["median"] < 3600, "con rete e destinataria sotto il nodo la consegna e' in meno di un'ora")
check(s["confirmed"] > 0.95, "la conferma arriva al mittente dopo la consegna")
s = sp.summarize(sp.Config(net=lambda t: False, p_radio=0.5), n=100)
check(s["delivered"] == 1.0, "senza Internet la radio fra i nodi consegna")
s = sp.summarize(sp.Config(net=lambda t: False), n=100)
check(s["delivered"] == 0.0 and s["confirmed"] == 0.0, "nodi fuori portata e destinataria che non transita: nessuna consegna")
check(s["attempts"] < 40, "anche senza consegna i tentativi restano pochi (%.1f in 7 giorni)" % s["attempts"])
s = sp.summarize(sp.Config(net=lambda t: t > 3 * sp.DAY), n=100)
s2 = sp.summarize(sp.Config(net=lambda t: t > 3 * sp.DAY, event_triggers=False), n=100)
check(s["delivered"] == 1.0 and s["median"] <= s2["median"], "al ritorno di Internet il tentativo subito non peggiora e di solito accorcia l'attesa")
s = sp.summarize(sp.Config(net=lambda t: False, b_under_nb=lambda rng, hh: []), n=60)
check(s["delivered"] == 0.0, "nessuna consegna oltre la scadenza di 7 giorni")
print("FALLITI: %d" % fails if fails else "TUTTO OK")
sys.exit(1 if fails else 0)
