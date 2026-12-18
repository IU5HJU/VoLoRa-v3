#!/usr/bin/env python3
"""Stima dello spazio dello storico delle coperture (docs/copertura-spazio-v3.md).

Misura la dimensione vera di una riga dello storico (JSON) e il rapporto gzip su
dati INVENTATI con la stessa forma; il numero di punti al giorno viene da ipotesi
dichiarate (SCENARI), non da misure su schede o sul reflector.
"""
import gzip, json, random

MESE_GIORNI = 30
SEMESTRE_GIORNI = 183            # 6 mesi (365/2)
BEACON_FERMO_ORA = 6             # fermo: 1 BEACON ogni 10 min (docs/posizione-r10-v3.md)
BEACON_MOTO_ORA = 60             # in movimento: al massimo 1 al minuto (limite alto)

# nome, mobili sentite, ore attive al giorno, quota in movimento, punti R5 al giorno
SCENARI = [
    ("piccolo (5 mobili)", 5, 8, 0.2, 50),
    ("medio (20 mobili)", 20, 8, 0.2, 200),
    ("grande (50 mobili)", 50, 12, 0.3, 500),
    ("limite (50 mobili, 24 h, tutte in movimento)", 50, 24, 1.0, 1000),
]


def riga(rnd, t, nodo, mobili):
    p = {"t": t, "n": nodo, "m": rnd.choice(mobili),
         "la": round(43.0 + rnd.random() * 0.5, 5), "lo": round(11.0 + rnd.random() * 0.5, 5),
         "r": rnd.choice([5, 10, 10, 10]), "rssi": rnd.randint(-135, -60),
         "snr": round(rnd.uniform(-20, 12), 1)}
    return json.dumps(p, separators=(",", ":"))


def misura(n=200000):
    rnd = random.Random(1)
    mobili = ["IU5HJU", "IK5ABC", "IZ5FSN", "IW5DEF", "IZ5QRS", "IK5MNO", "IU5XYZ", "IZ5LMN"] * 6
    righe = [riga(rnd, 1766000000 + i * 17 // 3, "IU5HJU/N", mobili) for i in range(n)]
    blob = ("\n".join(righe) + "\n").encode()
    gz = gzip.compress(blob, 9)
    return len(blob) / n, len(gz) / n


def punti_giorno(mobili, ore, moto, r5):
    b = ore * (BEACON_FERMO_ORA * (1 - moto) + BEACON_MOTO_ORA * moto)
    return mobili * b + r5


def mb(x):
    return x / 1e6


if __name__ == "__main__":
    raw, gz = misura()
    print(f"Riga JSON: {raw:.1f} byte; gzip -9: {gz:.1f} byte per riga (rapporto {raw / gz:.1f}:1)")
    print()
    print("| Scenario (per nodo) | punti/giorno | MB/mese (grezzo) | MB/mese (gz) | 6 mesi (gz) |")
    print("|---|---|---|---|---|")
    for nome, mob, ore, moto, r5 in SCENARI:
        pg = punti_giorno(mob, ore, moto, r5)
        print(f"| {nome} | {pg:.0f} | {mb(pg * MESE_GIORNI * raw):.1f} | {mb(pg * MESE_GIORNI * gz):.1f} | {mb(pg * SEMESTRE_GIORNI * gz):.0f} |")
    print()
    print("Disco a regime con rotazione di 6 mesi: 5 mesi chiusi (gz) + 1 mese in corso (grezzo, al massimo)")
    print("| Scenario | 1 nodo | 10 nodi | 50 nodi |")
    print("|---|---|---|---|")
    for nome, mob, ore, moto, r5 in SCENARI:
        pg = punti_giorno(mob, ore, moto, r5)
        um = mb(pg * MESE_GIORNI * raw) + 5 * mb(pg * MESE_GIORNI * gz)
        print(f"| {nome} | {um:.0f} MB | {um * 10:.0f} MB | {um * 50:.0f} MB |")
