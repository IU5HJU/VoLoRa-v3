#!/usr/bin/env python3
"""Studio (30/11/2026): una stazione MOBILE in movimento fra due nodi isofrequenza A e B che hanno lo stesso oggetto da darle (per esempio un messaggio con immagine per tutta la zona).
Confronta, sullo stesso percorso e sulle stesse perdite:
  selettiva : sessione con un nodo alla volta (HELLO, OFFER, ACCEPT, STATUS a finestre di 16 frame, si rimanda cio' che manca); se il collegamento cade la mobile rifa' l'incontro
              con il nodo che sente meglio (voto dei nodi: vince il margine piu' alto) e manda la sua mappa dei pezzi;
  fontana   : carosello a turni dall'orologio: i due nodi trasmettono a turno simboli a fontana (sistematica, ESI = contatore x 2 + indice del nodo, generazioni da 32), senza
              sessione e senza ritorno; la mobile raccoglie quello che sente da chiunque.
Modello di canale: perdita a legge logaritmica con esponente n, ombreggiamento lento AR(1) indipendente per nodo (sigma 6 dB, correlazione 20 s), affievolimento veloce 1,5 dB per frame,
probabilita' di riuscita del frame come nel simulatore delle immagini (sigmoide sul margine). STUDIO: nessuna misura, perdite non calibrate. Uso: python3 tools/sim_mobile_iso.py"""
import math
import os
import random
import statistics
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fontana  # noqa: E402
import protocollo_immagini as pi  # noqa: E402

GUARD = 0.15
WINDOW = 16
TX_DBM = 17.0
PL0_DB = 100.0      # perdita a 1 km (ambiente urbano/suburbano, antenne basse)
PL_EXP = 3.5
SH_SIGMA, SH_TAU, FAST_DB = 6.0, 20.0, 1.5


class Link:
    """Livello ricevuto dal nodo (x_node, km) alla mobile nel tempo: perdita + ombreggiamento lento + affievolimento veloce."""
    def __init__(self, x_node, rng):
        self.x, self.rng, self.sh, self.t_last = x_node, rng, rng.gauss(0, SH_SIGMA), 0.0

    def prx(self, t, x_mobile):
        dt = max(0.0, t - self.t_last)
        if dt > 0:
            rho = math.exp(-dt / SH_TAU)
            self.sh = rho * self.sh + math.sqrt(1 - rho * rho) * self.rng.gauss(0, SH_SIGMA)
            self.t_last = t
        d = max(abs(x_mobile - self.x), 0.1)
        return TX_DBM - PL0_DB - 10 * PL_EXP * math.log10(d) + self.sh + self.rng.gauss(0, FAST_DB)

    def ok(self, t, x_mobile, rung, nbytes):
        p = self.prx(t, x_mobile)
        x = p - pi.sensitivity_dbm(rung)
        p_ok = (1.0 / (1.0 + math.exp(-x / 0.8))) ** (max(nbytes, 1) / 64.0)
        return self.rng.random() < p_ok, p


def world(seed, D):
    rng = random.Random(seed)
    return [Link(0.0, random.Random(rng.random())), Link(D, random.Random(rng.random()))], rng


def selettiva(rung, size, D, v_kmh, x0, x1, seed):
    """Ritorna (tempo di completamento o None, frame dati dei nodi, numero di incontri)."""
    links, rng = world(seed, D)
    chunk = pi.chunk_size(rung)
    K = math.ceil(size / chunk)
    tf = pi.frame_airtime_s(rung, chunk + pi.DATA_HEADER)
    ts = pi.frame_airtime_s(rung, 24) + GUARD
    t_small = pi.frame_airtime_s(rung, 30) + GUARD
    v = v_kmh / 3600.0                              # km/s
    T = (x1 - x0) / v
    have = [False] * K
    known = [False] * K                              # cio' che il nodo sa (dall'ultimo STATUS sentito)
    t, frames, meets = 0.0, 0, 0
    serving = None
    fails = 0

    def xm():
        return x0 + v * t

    while t < T:
        if all(have):
            return t, frames, meets
        if serving is None:                                     # incontro: HELLO, risposta, OFFER, ACCEPT; vince il nodo con il margine piu' alto
            best = max((0, 1), key=lambda i: links[i].prx(t, xm()))
            okall = True
            for _ in range(4):
                okf, _p = links[best].ok(t, xm(), rung, 30)
                t += t_small
                okall = okall and okf
            meets += 1
            if okall:
                serving = best
                known = list(have)                                  # la mobile manda la sua mappa dei pezzi
                okf, _p = links[serving].ok(t, xm(), rung, 24)
                t += ts
                if not okf:
                    serving, known = None, [False] * K
                fails = 0
            else:
                t += 5.0 * (0.8 + 0.4 * rng.random())
            continue
        need = [k for k in range(K) if not known[k]][:WINDOW]
        if not need:                                            # il nodo crede di aver finito: manda DONE
            known = list(have)
            if all(have):
                return t, frames, meets
            need = [k for k in range(K) if not have[k]][:WINDOW]
            known = [False if not h else True for h in have]
        for k in need:
            okf, _p = links[serving].ok(t, xm(), rung, chunk + pi.DATA_HEADER)
            t += tf
            frames += 1
            if okf:
                have[k] = True
        okf, _p = links[serving].ok(t, xm(), rung, 24)
        t += GUARD + ts
        if okf:
            known = list(have)
            fails = 0
        else:
            fails += 1
            if fails >= 2:                                      # due STATUS persi: sessione caduta, si rifa' l'incontro
                serving, known, fails = None, [False] * K, 0
    return (t if all(have) else None), frames, meets


def fontana_carosello(rung, size, D, v_kmh, x0, x1, seed, gen=32):
    """Carosello a turni: nodi A e B a turno ogni TURNO frame; la mobile raccoglie da chiunque senta. Ritorna (tempo o None, frame dei nodi)."""
    links, rng = world(seed, D)
    chunk = pi.chunk_size(rung)
    K = math.ceil(size / chunk)
    tf = pi.frame_airtime_s(rung, chunk + pi.DATA_HEADER)
    v = v_kmh / 3600.0
    T = (x1 - x0) / v
    gl, i = [], 0
    while i < K:
        g = min(gen, K - i)
        gl.append(g)
        i += g
    rows = [dict() for _ in gl]
    n, t = 0, 0.0
    TURN = 8                                          # frame consecutivi di un nodo prima del turno dell'altro (turni dall'orologio)
    while t < T:
        node = (n // TURN) % 2
        gi = n % len(gl)
        esi = (n // len(gl))                          # contatore globale: gli ESI dei due nodi non coincidono mai (alternano i frame)
        m = fontana_mask(gi, esi, gl[gi])
        okf, _p = links[node].ok(t, x0 + v * t, rung, chunk + pi.DATA_HEADER)
        t += tf
        n += 1
        if okf:
            mm, r = m, rows[gi]
            while mm:
                p = mm.bit_length() - 1
                if p in r:
                    mm ^= r[p]
                else:
                    r[p] = mm
                    break
            if all(len(rows[j]) == gl[j] for j in range(len(gl))):
                return t, n
    return None, n


def fontana_libera(rung, size, D, v_kmh, x0, x1, seed, gen=32, cattura_db=6.0):
    """Carosello SENZA turni: i due nodi isofrequenza trasmettono sempre, ognuno per conto suo (ESI pari per A, dispari per B). Dove la mobile sente un solo nodo riceve tutto
    il suo flusso; dove li sente tutti e due i frame si sovrappongono e passa solo il piu' forte se supera l'altro di `cattura_db` (altrimenti niente). Ritorna (tempo o None, frame)."""
    links, rng = world(seed, D)
    chunk = pi.chunk_size(rung)
    K = math.ceil(size / chunk)
    tf = pi.frame_airtime_s(rung, chunk + pi.DATA_HEADER)
    v = v_kmh / 3600.0
    T = (x1 - x0) / v
    gl, i = [], 0
    while i < K:
        g = min(gen, K - i)
        gl.append(g)
        i += g
    rows = [dict() for _ in gl]
    sens = pi.sensitivity_dbm(rung)
    n, t = 0, 0.0
    while t < T:
        x = x0 + v * t
        p = [links[0].prx(t, x), links[1].prx(t, x)]
        strong = 0 if p[0] >= p[1] else 1
        weak = 1 - strong
        t += tf
        gi = n % len(gl)
        esi = 2 * (n // len(gl)) + strong
        n += 1
        if p[weak] >= sens - 3.0 and p[strong] - p[weak] < cattura_db:
            continue                                   # sovrapposizione senza cattura: nessuno dei due si sente
        xx = p[strong] - sens
        pok = (1.0 / (1.0 + math.exp(-xx / 0.8))) ** ((chunk + pi.DATA_HEADER) / 64.0)
        if rng.random() < pok:
            mm, r = fontana_mask(gi, esi, gl[gi]), rows[gi]
            while mm:
                pp = mm.bit_length() - 1
                if pp in r:
                    mm ^= r[pp]
                else:
                    r[pp] = mm
                    break
            if all(len(rows[j]) == gl[j] for j in range(len(gl))):
                return t, 2 * n
    return None, 2 * n


def fontana_mask(gi, esi, g):
    return fontana.sottoinsieme((7 << 8) ^ gi, esi, g, True)


def confronto(rung, size, D, v_kmh, lung, trials=100, seed=1):  # ritorna (selettiva, fontana a turni, fontana libera)
    """Percorsi di `lung` km che partono da un punto a caso fra 0,15 D e 0,5 D (la zona debole fra i due nodi), nello stesso modo per i due schemi."""
    rng = random.Random(seed)
    rs, rf, rl = [], [], []
    for i in range(trials):
        x0 = rng.uniform(0.15 * D, 0.5 * D)
        rs.append(selettiva(rung, size, D, v_kmh, x0, x0 + lung, seed * 1000 + i))
        rf.append(fontana_carosello(rung, size, D, v_kmh, x0, x0 + lung, seed * 1000 + i))
        rl.append(fontana_libera(rung, size, D, v_kmh, x0, x0 + lung, seed * 1000 + i))
    return rs, rf, rl


def riga(nome, res, trials):
    ok = [r for r in res if r[0] is not None]
    t = pi.fmt_time(statistics.median(r[0] for r in ok)) if ok else "-"
    fr = statistics.mean(r[1] for r in res)
    return "%-28s %6.0f %% %14s %12.0f" % (nome, 100.0 * len(ok) / trials, t, fr)


def main():
    size, trials, D = 5000, 200, 60.0
    print("Mobile fra due nodi isofrequenza a %.0f km: oggetto %d B, %d percorsi per caso, partenza a caso nella zona debole fra i nodi, ombreggiamento a caso." % (D, size, trials))
    print("Gradino fisso; 'arriva' = percentuale di percorsi in cui la mobile completa l'oggetto prima della fine del percorso.\n")
    for rung in (10, 11):
        print("gradino R%d (sensibilita' %.0f dBm; frame %.1f s)" % (rung, pi.sensitivity_dbm(rung), pi.frame_airtime_s(rung, pi.chunk_size(rung) + pi.DATA_HEADER)))
        for lung, v in ((10.0, 50.0), (20.0, 50.0), (20.0, 100.0), (40.0, 100.0)):
            print("  percorso di %.0f km a %.0f km/h (%s):" % (lung, v, pi.fmt_time(lung / v * 3600)))
            print("    %-28s %8s %14s %12s" % ("", "arriva", "tempo mediano", "frame dei nodi"))
            rs, rf, rl = confronto(rung, size, D, v, lung, trials)
            print("    " + riga("selettiva (sessione per nodo)", rs, trials))
            print("    " + riga("fontana, nodi a turni", rf, trials))
            print("    " + riga("fontana, nodi liberi (cattura)", rl, trials))
            print("    incontri medi della selettiva: %.1f" % statistics.mean(r[2] for r in rs))
        print()


if __name__ == "__main__":
    main()
