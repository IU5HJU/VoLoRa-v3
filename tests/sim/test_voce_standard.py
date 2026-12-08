#!/usr/bin/env python3
"""Voce standard V3 (tools/voce_standard.py, docs/voce-standard-v3.md): frame, turni, deduplica, ripetitore."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import frame_mesh as fm  # noqa: E402
import voce_diretta as vd  # noqa: E402
import voce_standard as vs  # noqa: E402

fails = 0


def check(c, msg):
    global fails
    print(("ok: " if c else "FALLITO: ") + msg)
    if not c:
        fails += 1


POS = {"loc": "JN53ml"}
A = bytes(range(192))
b0 = vs.enc(0, A, "IU5HJU", POS)
b1 = vs.enc(1, A, "IU5HJU", POS)
b10 = vs.enc(10, A, "IU5HJU", POS)
check(len(b0) == vd.frame_len(0, True) and len(b1) == vd.frame_len(0) and len(b10) == len(b0), "pacchetti da %d (con START) e %d byte; START ogni 10" % (len(b0), len(b1)))
d = vs.dec(b0)
check(d["start"] and d["call"] == "IU5HJU" and d["pos"] == POS and not d["relayed"] and d["payload"] == A, "decodifica: nominativo, posizione, audio")
check(not vs.dec(b1)["start"] and vs.dec(b10)["start"], "START solo nei pacchetti 0, 10, 20...")
r = vs.relay_copy(b1)
check(r is not None and vs.dec(r)["relayed"] and vs.dec(r)["payload"] == A and len(r) == len(b1), "copia del ripetitore: RELAYED, stesso audio, stessa lunghezza")
check(vs.relay_copy(r) is None, "un frame RELAYED non si ripete mai (niente anelli)")
check(fm.decode(r) is None, "la voce diretta V3 scarta i frame RELAYED (bit riservato)")
check(vs.dec(fm.enc_voce(1, 0, bytes(72))) is None and vs.dec(b0[:3]) is None, "altri modi e frame troncati: scartati")
check(vs.occupancy if False else vd.occupancy(0) < 0.4, "occupazione %.0f %%" % (100 * vd.occupancy(0)))
check(vs.TURN_MAX_PACKETS == 62, "turno massimo 30 s = 62 pacchetti")

# ricevitore: turno con copie doppie dal ripetitore, un pacchetto perso, fine con flag
rx = vs.TurnRx()
ev = []
t = 0.0
for s in range(12):
    last = s == 11
    b = vs.enc(s, A, "IU5HJU", POS, last=last)
    if s != 5:
        ev += rx.feed(b, t)
    ev += rx.feed(vs.relay_copy(b), t + 0.2) if s not in (5, 11) else []   # il 5 si perde anche dal ripetitore
    t += 0.48
audios = [e for e in ev if e[0] == "audio"]
check(len(audios) == 11 and [e[1] for e in audios] == [s for s in range(12) if s != 5], "11 pacchetti consegnati una sola volta, il 5 manca")
check(sum(1 for e in ev if e[0] == "doppio") == 10, "10 copie doppie scartate")
fine = [e for e in ev if e[0] == "fine"]
check(len(fine) == 1 and fine[0][1] == "IU5HJU" and fine[0][2] == 1, "fine turno dal flag, 1 pacchetto perso contato")
check(ev[0] == ("turno", "IU5HJU"), "inizio turno col nominativo")

# entrare a meta' turno: l'audio si sente subito, il nominativo arriva col prossimo START
rx = vs.TurnRx()
e1 = rx.feed(vs.enc(3, A, "IU5HJU", POS), 0.0)
check(e1 == [("turno", None), ("audio", 3, 192)] if False else ("audio", 3, 192) in e1 and ("turno", None) in e1, "ingresso a meta' turno: audio subito, nominativo ancora ignoto")
e2 = rx.feed(vs.enc(10, A, "IU5HJU", POS), 3.4)
check(("turno", "IU5HJU") in e2, "al prossimo START arriva il nominativo")

# due turni di fila: il secondo con seq 0 e senza flag di fine nel primo
rx = vs.TurnRx()
rx.feed(vs.enc(0, A, "IU5HJU", POS), 0.0); rx.feed(vs.enc(1, A, "IU5HJU", POS), 0.48)
e = rx.feed(vs.enc(0, A, "IK5XYZ", POS), 3.0)
check(("fine", "IU5HJU", 0) in e and ("turno", "IK5XYZ") in e, "nuovo turno di un altro nominativo dopo un silenzio")

# ripetitori: un ascoltatore lontano, 30 s di voce; regola vecchia (elezione a ogni pacchetto) contro un ripetitore per turno
res, old = {}, {}
for n in (1, 2, 3, 4):
    r = [vs.simulate_relay(n, 0.9, 0.9, 0.0, seed=sd) for sd in range(200)]
    o = [vs.simulate_relay(n, 0.9, 0.9, 0.0, seed=sd, one_per_turn=False) for sd in range(200)]
    tot = 200 * vs.TURN_MAX_PACKETS
    res[n] = (sum(x[0] for x in r) / tot, sum(x[1] for x in r) / tot, sum(x[2] for x in r) / tot)
    old[n] = (sum(x[0] for x in o) / tot, sum(x[1] for x in o) / tot)
    print("  %d ripetitori: un per turno consegnati %.1f %%, collisioni %.1f %%, trasmissioni %.2f per pacchetto | elezione a ogni pacchetto: consegnati %.1f %%, collisioni %.1f %%" % (n, 100 * res[n][0], 100 * res[n][1], res[n][2], 100 * old[n][0], 100 * old[n][1]))
check(all(abs(res[n][0] - res[1][0]) < 0.03 for n in res), "un ripetitore per turno: la consegna non cala con il numero di ripetitori")
check(all(res[n][1] < 0.02 for n in res) and all(res[n][2] < 1.05 for n in res), "collisioni sotto il 2 % e una sola trasmissione per pacchetto")
check(old[4][0] < res[4][0] - 0.05, "l'elezione a ogni pacchetto con 4 ripetitori e' peggiore (%.0f %% contro %.0f %%)" % (100 * old[4][0], 100 * res[4][0]))
# tempi: il ripetitore deve finire prima del pacchetto dopo del mobile
worst = vd.airtime_s(0, True) + vs.RELAY_SLOT_S * vs.RELAY_SLOTS + vd.airtime_s(0, True)
check(worst < vs.PACKET_S, "copia ripetuta finita in %.3f s, prima del pacchetto dopo (%.2f s)" % (worst, vs.PACKET_S))

# ripetitore ISO: conflitti di frequenza, ritardo per qualita', identificazione, memoria del vincitore
now = 10000.0
sent = [("IU5AAA/N", 433_475_000, now - 100), ("IU5BBB/N", 433_500_000, now - 100), ("IU5CCC/N", 433_900_000, now - 100), ("IU5DDD/N", 433_475_000, now - 4000)]
check(vs.conflitti(433_475_000, sent, now) == ["IU5AAA/N", "IU5BBB/N"], "conflitto con i nodi sentiti di recente su un canale sovrapposto (non con quello a 425 kHz, ne' con quello sentito 67 minuti fa)")
check(vs.conflitti(434_200_000, sent, now) == [], "nessun conflitto con frequenze diverse")
check(vs.ritardo_elezione(25) == 0 and abs(vs.ritardo_elezione(10) - 0.1) < 1e-9 and vs.ritardo_elezione(-3) == 0.2, "ritardo per qualita': 0 ms oltre 20 dB, 100 ms a 10 dB, 200 ms a 0 dB")
idn = vs.Identificazione()
check(not idn.da_fare(0), "nodo a riposo: nessuna identificazione")
idn.turno_finito(100.0)
check(not idn.da_fare(100.0) and not idn.da_fare(129.0) and idn.da_fare(131.0), "un turno solo: l'identificazione arriva a fine conversazione (30 s dopo)")
idn2 = vs.Identificazione()
for t in (100.0, 300.0, 500.0, 698.0):
    idn2.turno_finito(t)
check(not idn2.da_fare(599.0) and idn2.da_fare(701.0), "conversazione continua: la prima identificazione dopo 10 minuti dall'inizio")
idn2.fatto(701.0)
idn2.turno_finito(750.0)
check(not idn2.da_fare(770.0) and idn2.da_fare(781.0), "dopo l'identificazione, un nuovo turno: la prossima arriva 30 s dopo la sua fine")
i2 = vs.Identificazione(); i2.turno_finito(0.0); i2.fatto(1.0); i2.turno_finito(50.0)
check(not i2.da_fare(60.0) and i2.da_fare(81.0), "fine conversazione: 30 s senza turni dopo l'ultimo turno")
i2.fatto(81.0)
check(not i2.da_fare(5000.0), "dopo la fine conversazione resta zitto finche' non c'e' attivita'")
m = vs.Memoria("A")
check(m.deve_ripetere("IK5XYZ", 12.0, {"B": 10.0}, 0.0) and not vs.Memoria("B").deve_ripetere("IK5XYZ", 10.0, {"A": 12.0}, 0.0), "elezione: vince il margine piu' alto")
check(m.deve_ripetere("IK5XYZ", 10.0, {"B": 12.5}, 60.0), "isteresi: B supera A di 2,5 dB (meno di 3): A resta il vincitore")
check(not m.deve_ripetere("IK5XYZ", 10.0, {"B": 14.0}, 120.0), "B supera A di 4 dB: passa a B")
check(not m.deve_ripetere("IK5XYZ", 20.0, {"B": 14.0}, 130.0, turno_in_corso=True), "a meta' turno non si cambia nodo")
check(m.deve_ripetere("IK5XYZ", 20.0, {"B": 14.0}, 1000.0), "dopo 5 minuti la memoria e' scaduta: si rivota")
sys.exit(1 if fails else 0)
