#!/usr/bin/env python3
"""Protocollo immagini V3 (docs/protocollo-immagini.md) come PROTOCOLLO, senza canale e senza orologio: tre pezzi indipendenti che il simulatore (tools/sim_immagini.py)
e, in futuro, il firmware (firmware/v3) fanno girare sul loro mezzo.

 * `Link`      lo stato del collegamento di una stazione: gradino, silenzio, ricerca a calendario, "tenuta" del gradino.
 * `Receiver`  il ricevitore: reagisce a un frame ricevuto con un frame di risposta; compone STATUS e PROBE-REPORT; tiene i pezzi.
 * `Sender`    il mittente: un PROCESSO (generatore) che, per ogni passo, CHIEDE al mezzo di fare qualcosa (azioni) e riceve la risposta. Non vede il canale, non vede
               il ricevitore, non vede l'orologio se non attraverso il tempo che il mezzo gli passa a ogni ripresa.

Azioni del mittente (tuple, il primo elemento dice quale):
  ("exchange", frame, atteso, tentativi)   manda un frame e aspetta la risposta del tipo atteso; risposta: frame decodificato o None
  ("probe", [frame...])                    raffica di PROBE e PROBE-REPORT del ricevitore; risposta: report decodificato o None
  ("modeset", frame, gradino)              MODE-SET e MODE-ACK; il ricevitore passa al nuovo gradino dopo l'ACK; risposta: ACK decodificato o None
  ("burst", [frame...])                    frame trasmessi di seguito (dati, abort); nessuna risposta
  ("status",)                              attesa dello STATUS dopo una finestra; risposta: STATUS decodificato o None
  ("wait", secondi)                        il mittente aspetta
  ("rand",)                                un numero casuale in [0, 1)
  ("setrung", gradino)                     il mittente passa a un altro gradino
  ("holdclear",)                           il mittente smette di tenere il gradino
  ("legacy",)                              (solo simulatore, confronto) vecchia ricerca che torna a R10
  ("note", testo)                          riga di diario
Ad ogni ripresa il mezzo aggiorna `sender.t` (ora), `sender.rung` (gradino) e `sender.lost` (in ricerca).
Il mittente finisce con `Failure(motivo)` oppure con la restituzione (livelli consegnati, byte consegnati).
Questa e' la parte che il firmware C++ riprende (firmware/v3/src, prove di conformita' con vettori generati da qui)."""
import math
import os
import statistics
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import frame_mesh as fm  # noqa: E402
import limiti_chip as lim  # noqa: E402
import protocollo_immagini as pi  # noqa: E402
from img_frames import (F_LAST_OBJECT, F_LAST_WINDOW, F_LAYER_END, F_RETX, OBJ_BLOCK, PROBE_BYTES, T, enc_abort, enc_accept, enc_data, enc_done, enc_hello,  # noqa: E402
                        enc_mode_ack, enc_mode_set, enc_offer, enc_probe, enc_probe_report, enc_status)

GUARD_S = 0.15            # commutazione trasmissione-ricezione
WINDOW_FRAMES = 16        # frame per finestra (di base)
MARGIN_UP_DB = 6.0        # margine richiesto per salire
LOSS_DOWN = 0.25          # perdita di una finestra che fa scendere
LOSS_UP = 0.02            # perdita sotto la quale si puo' salire
UP_WINDOWS = 3            # finestre di fila sotto LOSS_UP prima di tentare la salita
PROBE_COUNT = 8
PROBE_OK = 0.75
STATUS_RETRIES = 3
GIVE_UP_S = 900.0         # senza progressi per tanto tempo: si rinuncia

SCAN_ORDER = (10, 11, 10, 12, 10, 13, 10, 14)   # calendario della ricerca: R10 a ogni secondo turno (il collegamento spesso torna), i gradini lenti a rotazione


def scan_dwell_s(rid):
    """Quanto si resta a un gradino della ricerca: almeno 120 s e abbastanza per tre HELLO."""
    return max(120.0, 3.0 * (pi.frame_airtime_s(rid, 25) + 2 * GUARD_S))


def scan_rung(elapsed_s, order=SCAN_ORDER):
    """Gradino del calendario `elapsed_s` secondi dopo l'inizio della ricerca (il calendario ricomincia dopo l'ultimo gradino)."""
    cycle = sum(scan_dwell_s(r) for r in order)
    e = elapsed_s % cycle
    for r in order:
        d = scan_dwell_s(r)
        if e < d:
            return r
        e -= d
    return order[-1]


def fallback_s(rid):
    return max(30.0, 12.0 * pi.frame_airtime_s(rid, pi.DATA_HEADER + 2 * pi.PIECE))


def scan_order_for(chip_a, mask_a, chip_b, mask_b):
    """Calendario della ricerca ristretto ai gradini che entrambe le stazioni hanno annunciato."""
    m = lim.common_mask(chip_a, mask_a, chip_b, mask_b)
    return tuple(r for r in SCAN_ORDER if m >> r & 1) or (pi.RENDEZVOUS,)


SWITCH_QUARTA_AL_NUOVO = True      # 17/12/2026: dopo le tre ripetizioni del MODE-SET una quarta al gradino nuovo (il ricevitore passa comunque dopo l'ACK)


class Failure(Exception):
    pass


# --------------------------------------------------------------------------------------------------------------------------------- il collegamento
class Link:
    """Stato del collegamento di una stazione (gradino, silenzio, ricerca). Il mezzo lo aggiorna a ogni passaggio di tempo e a ogni frame trasmesso o sentito."""

    def __init__(self, name):
        self.name = name
        self.rung = pi.RENDEZVOUS
        self.last_heard = 0.0     # ultimo istante di attivita': frame sentito o trasmissione propria
        self.had_link = False     # ha sentito almeno un frame in questa sessione (prima la ricerca non c'e': si e' ancora all'incontro)
        self.hold_until = 0.0     # il ricevitore resta al gradino per un po' dopo aver risposto a un HELLO, per dare tempo alle prove
        self.hold = False         # il mittente tiene il gradino dopo la risposta a un HELLO, in attesa che una prova confermi
        self.lost_since = None    # istante in cui e' scaduto il timer di ascolto: da qui in poi vale il calendario della ricerca

    def tick(self, t, scan_order, ricerca="calendario"):
        """Dopo un lungo silenzio in ascolto la stazione entra in ricerca: segue il calendario dei gradini (stesso per entrambe, in funzione del tempo).
        Con ricerca="r10" (vecchio comportamento, per confronto) torna solo al gradino di incontro. Ritorna gli eventi: ('fallback', silenzio, gradino), ('rung', vecchio, nuovo)."""
        ev = []
        if self.lost_since is None and self.had_link and t - self.last_heard > fallback_s(self.rung):
            self.lost_since = self.last_heard + fallback_s(self.rung)
            ev.append(("fallback", t - self.last_heard, self.rung))
        if self.lost_since is not None and not self.hold and t >= self.hold_until:
            new = scan_rung(t - self.lost_since, scan_order()) if ricerca == "calendario" else pi.RENDEZVOUS
            if new != self.rung:
                ev.append(("rung", self.rung, new))
            self.rung = new
        return ev

    def set_rung(self, rid):
        ev = [("rung", self.rung, rid)] if self.rung != rid else []
        self.rung = rid
        return ev

    def on_tx(self, t):
        self.last_heard = t      # il tempo in cui si trasmette non e' silenzio: il fallback conta solo l'ascolto senza risposta

    def on_heard(self, t, tipo, reply):
        """Un frame sentito (tipo None se non decodificabile)."""
        self.last_heard = t
        self.had_link = True
        if tipo == T["HELLO"]:
            if reply:
                self.hold = True      # il mittente ha la risposta: tiene il gradino, ma resta in ricerca finche' una prova non e' confermata
            # un HELLO senza risposta non fa uscire il ricevitore dalla ricerca: continua il suo calendario
        else:
            self.lost_since = None    # frame diverso da HELLO: collegamento ristabilito
            self.hold = False


# --------------------------------------------------------------------------------------------------------------------------------- il ricevitore
class Reply:
    """Cosa fa il ricevitore dopo un frame: un frame di risposta (o None), un nuovo `hold_until`, un cambio di gradino dopo la trasmissione della risposta."""
    __slots__ = ("frame", "hold_until", "rung_after")

    def __init__(self, frame=None, hold_until=None, rung_after=None):
        self.frame, self.hold_until, self.rung_after = frame, hold_until, rung_after


class Receiver:
    def __init__(self, call, chip, tcxo, window, incontro, accept=True, max_bytes=None):
        self.call, self.chip, self.tcxo, self.window, self.incontro = call, chip, tcxo, window, incontro
        self.accept, self.max_bytes = accept, max_bytes        # cancello per le offerte: se non accetta, l'OFFER resta senza risposta (nel gruppo: non si risponde nel proprio slot)
        self.pp = None                                          # ping-pong: dall'OFFER di un ripetitore (opzione 9)
        self.dest_call = None                                   # destinatario dell'ultimo OFFER (opzione 5)
        self.radio_only = False                                 # invio via nodo con NET spento (opzione 11 = 1)
        self.final_call = None                                  # destinatario finale dell'ultimo OFFER (opzione 10, invio via nodo)
        self.hello_slot = None                                  # CQ di gruppo: slot di risposta nel giro dell'HELLO (prima di entrare nel gruppo)
        self.gsess = None                                       # CQ di gruppo: sessione per cui ho risposto all'HELLO (candidato)
        self.group, self.slot = None, None                      # CQ di gruppo: elenco dei partecipanti e il mio slot (posizione nell'elenco)
        self.sess = 0
        self.s_caps = None
        self.have = []
        self.info = None
        self.window_heard = 0
        self.rssi, self.snr = [], []
        self.probe_heard = 0
        self.probe_count = 0
        self.probe_rung = 0
        self.pending = None
        self.done = None          # (CRC giusto?, livelli, byte) dopo un DONE
        self.k = 1                # pezzi per frame DATA: si impara dal HELLO (al gradino in cui ci si trova) e dal MODE-SET
        self.peer_chip = None
        self.win_max = -1         # indice piu' alto di frame sentito nella finestra (0-15)
        self.win_last = -1        # indice del frame con il flag di ultima finestra, se sentito
        self.ignored = []         # sessioni destinate ad altri (le ultime 4): non si risponde e non si cambia stato

    def mask(self):
        return lim.rung_mask(self.chip, self.tcxo)

    def scan_order(self):
        """Il calendario della ricerca: serve la maschera dell'altra stazione, che il ricevitore conosce dal HELLO."""
        if self.s_caps is None:
            return (pi.RENDEZVOUS,)
        return scan_order_for(self.chip, self.mask(), "SX1262" if self.s_caps["chip"] == "SX1262" else "SX1278", self.s_caps["rung_mask"])

    def not_for_me(self, f):
        """Invio indirizzato (30/11/2026): HELLO e OFFER portano il destinatario (opzione OPT_DEST). Se non e' il mio nominativo ne' CQ la sessione e' di altri: si ricorda e si resta zitti.
        Senza l'opzione vale come prima (si risponde). I frame delle sessioni ricordate (MODE-SET, PROBE, DATA, DONE...) si ignorano; una sessione mai vista si tratta come prima."""
        tp, sess = f["tipo"], f["sess"]
        if (tp == T["HELLO"] and not f["reply"]) or tp == T["OFFER"]:
            dest = (f.get("opts") or {}).get(fm.OPT_DEST)
            if dest is not None:
                d = dest.decode("ascii", "replace").upper()
                if d not in ("CQ", self.call.upper()) and not self.is_relay_for(f):
                    if sess not in self.ignored:
                        self.ignored = (self.ignored + [sess])[-4:]
                    return True
                if sess in self.ignored:           # ora e' per me: ripristina
                    self.ignored.remove(sess)
                return False
        return sess in self.ignored

    def is_relay_for(self, f):
        """Ripetitore (decisione del 01/12/2026): l'OFFER e' per un altro destinatario, ma io sono nell'elenco dei partecipanti con il ruolo ripetitore (OPT_ROLE = 1): la sessione e' anche mia."""
        o = f.get("opts") or {}
        g, r = o.get(fm.OPT_GROUP), o.get(fm.OPT_ROLE)
        if g is None or r is None:
            return False
        calls = [c.upper() for c in fm.unpack_group(g)]
        return self.call.upper() in calls and calls.index(self.call.upper()) < len(r) and r[calls.index(self.call.upper())] == 1

    def reply_slot(self):
        """Slot di risposta nel CQ di gruppo (None = invio punto-punto: si risponde subito). Dopo l'OFFER e' la mia posizione nell'elenco; prima, quello dell'HELLO."""
        if self.gsess is None or self.gsess != self.sess:
            return None                                          # la sessione attuale non e' un CQ di gruppo (lo slot di una vecchia sessione non vale)
        return self.slot if self.slot is not None else self.hello_slot

    def on_frame(self, f, rssi, snr, t, rung, lost):
        """Il ricevitore reagisce a un frame decodificato (sentito con `rssi` e `snr`) all'ora `t`, al gradino `rung`, in ricerca se `lost`."""
        tp = f["tipo"]
        if self.not_for_me(f):
            return Reply()
        if self.gsess == f["sess"] and self.group is None and tp not in (T["HELLO"], T["OFFER"]):
            return Reply()                                      # candidato del CQ di gruppo che non e' nell'elenco (o ha rifiutato): resta zitto
        self.sess = f["sess"]
        if tp == T["HELLO"] and not f["reply"]:
            self.s_caps = f
            self.peer_chip = f["chip"]
            self.k = min(pi.pieces_per_frame(rung, self.chip), pi.pieces_per_frame(rung, self.peer_chip))
            hold = t + max(60.0, 12.0 * pi.frame_airtime_s(rung, PROBE_BYTES)) if lost else None     # in ricerca: resta qui il tempo di 12 frame, poi riprende il calendario
            kw = dict(rssi=rssi, snr=snr) if self.incontro == "hello" else {}
            sl = (f.get("opts") or {}).get(fm.OPT_SLOTS)
            if sl is not None:                                  # CQ di gruppo: rispondo nel mio slot di questo giro
                known = (f.get("opts") or {}).get(fm.OPT_GROUP)  # nominativi gia' sentiti dal mittente: tacciono
                if known is not None and self.call.upper() in [c.upper() for c in fm.unpack_group(known)]:
                    return Reply()
                self.hello_slot = fm.slot_of(self.call, sl[1], sl[0])
                self.slot = self.group = None
                self.gsess = f["sess"]
            return Reply(enc_hello(self.sess, self.call, self.chip, self.mask(), pi.max_frame(pi.RENDEZVOUS, self.chip), 100, reply=True, **kw), hold_until=hold)
        if tp == T["PROBE"]:
            if f["idx"] == 0:
                self.rssi, self.snr, self.probe_heard = [], [], 0
            self.rssi.append(rssi)
            self.snr.append(snr)
            self.probe_heard += 1
            self.probe_count = f["count"]
            self.probe_rung = f["rung"]
            return Reply()
        if tp == T["MODE_SET"]:
            self.pending = (f["rung"], f["k"])
            self.k = f["k"]
            return Reply(enc_mode_ack(self.sess, f["rung"]), rung_after=f["rung"])
        if tp == T["OFFER"]:
            if not self.accept or (self.max_bytes is not None and f["size"] > self.max_bytes):
                self.ignored = (self.ignored + [f["sess"]])[-4:]
                return Reply()                                  # non accetta: tace, anche per i frame successivi di questa sessione
            g = (f.get("opts") or {}).get(fm.OPT_GROUP)
            if g is not None:                                   # CQ di gruppo: sono nell'elenco? la mia posizione e' il mio slot
                calls = fm.unpack_group(g)
                mine = [i for i, c in enumerate(calls) if c.upper() == self.call.upper()]
                if not mine:
                    self.ignored = (self.ignored + [f["sess"]])[-4:]
                    return Reply()
                self.group, self.slot = calls, mine[0]
                self.gsess = f["sess"]                                # anche senza HELLO a slot (ripetitori, 02/12/2026): si risponde nel proprio slot
            pp = (f.get("opts") or {}).get(fm.OPT_PP)
            if pp is not None and len(pp) == 3:
                self.pp = dict(relays=pp[0], guard_ms=pp[1] * 10, rung=pp[2])          # ping-pong: quanti ripetitori e a che gradino (02/12/2026)
            dest = (f.get("opts") or {}).get(fm.OPT_DEST)
            self.dest_call = dest.decode("ascii", "replace") if dest is not None else None
            fin = (f.get("opts") or {}).get(fm.OPT_FINAL)
            self.final_call = fin.decode("ascii", "replace") if fin is not None else None
            self.radio_only = (f.get("opts") or {}).get(fm.OPT_ROUTE) == b"\x01"
            i0 = self.info
            if i0 is not None and self.done is None and i0["sess"] != f["sess"] and (i0["size"], i0["npieces"], tuple(i0["layer_ends"]), i0["crc"]) == (f["size"], f["npieces"], tuple(f["layer_ends"]), f["crc"]):
                return Reply(enc_accept(self.sess, len(f["layer_ends"]), self.window, 1))     # lo stesso oggetto in un'altra sessione (un ripetitore, 01/12/2026): una mappa sola, non si ricomincia
            self.info = f
            self.have = [None] * f["npieces"]
            return Reply(enc_accept(self.sess, len(f["layer_ends"]), self.window, 1))
        if tp == T["DATA"]:
            self.window_heard += 1
            self.rssi.append(rssi)
            self.snr.append(snr)
            self.win_max = max(self.win_max, f["widx"])
            if f["flags"] & F_LAST_WINDOW:
                self.win_last = f["widx"]
            off, pl = f["offset"], f["payload"]
            for i in range(math.ceil(len(pl) / pi.PIECE)):
                if off + i < len(self.have):
                    self.have[off + i] = pl[i * pi.PIECE:(i + 1) * pi.PIECE]
            return Reply()
        if tp == T["DONE"]:
            n_ok = 0
            for p in self.have:
                if p is None:
                    break
                n_ok += 1
            data = b"".join(self.have[:n_ok])[:f["nbytes"]]
            self.done = (len(data) == f["nbytes"] and (zlib.crc32(data) & 0xFFFFFFFF) == f["crc"], f["layers"], len(data))
            return Reply(enc_status(self.sess, n_ok, 0, 0, 0, 0, f["layers"], flags=1))
        return Reply()

    def sent_blocks(self):
        """Quanti frame sono partiti nella finestra, ricavato dagli indici di finestra dei frame sentiti: dal frame di ultima finestra se si e' sentito, altrimenti dal piu' alto
        indice sentito (se si perdono gli ultimi frame la perdita risulta un po' piu' bassa del vero)."""
        return (self.win_last if self.win_last >= 0 else self.win_max) + 1

    def status(self):
        """STATUS alla fine di una finestra: base = primo pezzo mancante, un bit per blocco di k pezzi; la perdita e' misurata sui frame della finestra."""
        sent_blocks, k = self.sent_blocks(), self.k
        have = self.have
        base = 0
        while base < len(have) and have[base] is not None:
            base += 1
        bm = 0
        for i in range(64):
            lo = base + i * k
            if lo >= len(have):
                break
            if all(x is not None for x in have[lo:lo + k]):
                bm |= 1 << (63 - i)
        rs = statistics.mean(self.rssi) if self.rssi else -128
        sn = statistics.mean(self.snr) if self.snr else -128
        loss = 100.0 * (1 - min(self.window_heard, sent_blocks) / sent_blocks) if sent_blocks else 0.0
        ld = sum(1 for e in self.info["layer_ends"] if base >= e) if self.info else 0
        self.rssi, self.snr = [], []
        self.window_heard = 0
        self.win_max = self.win_last = -1
        return enc_status(self.sess, base, bm, rs, sn, loss, ld)

    def probe_report(self):
        """Il PROBE-REPORT a timer, dopo la raffica, se ha sentito almeno un PROBE (come lo STATUS dopo una finestra); None se non ne ha sentiti."""
        if self.probe_heard == 0:
            return None
        rs, sn = statistics.mean(self.rssi), statistics.mean(self.snr)
        rep = enc_probe_report(self.sess, self.probe_rung, self.probe_count, self.probe_heard, rs, sn)
        self.rssi, self.snr = [], []
        self.probe_heard = 0
        return rep


# --------------------------------------------------------------------------------------------------------------------------------- il mittente
class Sender:
    def __init__(self, sess, call, chip, tcxo, obj, layer_ends, budget, window, ricerca="calendario", probes_r10=PROBE_COUNT, dest=None, group=None, final=None, radio_only=False):
        self.sess, self.call, self.chip, self.tcxo = sess, call, chip, tcxo
        self.group = group                # CQ di gruppo (30/11/2026): numero di slot di risposta (al massimo 8); None = invio punto-punto
        self.members = []                 # CQ di gruppo: partecipanti {call, alive, silent, acked}; la posizione nell'elenco e' lo slot di risposta
        self.offer_sent = False
        self.cover = {}                   # CQ di gruppo: nominativo -> RSSI con cui e' stato sentito all'incontro (la copertura)
        self.outside = []                 # CQ di gruppo: nominativi sentiti ma lasciati fuori dalla media
        self.done_got = set()             # CQ di gruppo: posizioni dei partecipanti che hanno confermato il DONE
        if group:
            dest = "CQ"
        self.dest_opts = [fm.opt_dest(dest)] if dest else None     # destinatario in HELLO e OFFER (opzione); None = come prima
        self.offer_opts = (self.dest_opts or []) + ([fm.opt_final(final)] if final else []) + ([fm.opt_route(True)] if final and radio_only else []) or None     # via nodo (06/12/2026): nell'OFFER anche il destinatario finale (opzione 10)
        self.obj, self.layer_ends, self.budget, self.window, self.ricerca, self.probes_r10 = obj, list(layer_ends), budget, window, ricerca, probes_r10
        self.npieces = math.ceil(len(obj) / pi.PIECE)
        if self.npieces > 4096:
            raise ValueError("oggetto oltre i 64 kB: il campo del primo pezzo e' di 12 bit")
        if window > 16:
            raise ValueError("la finestra ha al massimo 16 frame (4 bit di indice)")
        # il mezzo li aggiorna a ogni ripresa
        self.t, self.rung, self.lost = 0.0, pi.RENDEZVOUS, False
        # cio' che il mittente impara
        self.caps = None
        self.peer_chip = None
        self.hello_metrics = None
        self.rssi_est = None
        self.just_reconnected = False
        self.k_now = None
        self.t_hello = 0.0
        self.t_transfer0 = None
        self.result = None

    def mask(self):
        return lim.rung_mask(self.chip, self.tcxo)

    def k_for(self, rid):
        """Pezzi per frame DATA a un gradino: il minimo fra i due chip (devono capirsi)."""
        return min(pi.pieces_per_frame(rid, self.chip), pi.pieces_per_frame(rid, self.peer_chip))

    def allowed(self):
        m = lim.common_mask(self.chip, self.mask(), self.peer_chip, self.caps["rung_mask"])
        return [r for r in range(len(pi.RUNGS)) if m >> r & 1]

    def scan_order(self):
        return scan_order_for(self.chip, self.mask(), self.peer_chip, self.caps["rung_mask"])

    def hello_frame(self):
        return enc_hello(self.sess, self.call, self.chip, self.mask(), pi.max_frame(10, self.chip), 100, opts=self.dest_opts)

    def give_up(self):
        """Tempo senza progressi dopo cui si rinuncia: 15 minuti, o quattro finestre al gradino attuale se sono piu' lunghe."""
        return max(GIVE_UP_S, 4.0 * self.window * pi.frame_airtime_s(self.rung, pi.DATA_HEADER + 2 * pi.PIECE))

    # ----- il processo -----
    def proc(self):
        if self.group:
            yield from self.phase_hello_group()
            yield from self.offer_group()
            yield from self.negotiate()
            yield from self.phase_transfer()
            return self.result
        yield from self.phase_hello()
        yield from self.negotiate()
        yield from self.phase_transfer()
        return self.result

    def phase_hello(self):
        wait = 5.0
        t0 = self.t
        while True:
            r = yield ("exchange", self.hello_frame(), T["HELLO"], 1)
            if r is not None:
                self.caps = r
                self.peer_chip = r["chip"]
                if "rssi" in r:
                    self.hello_metrics = (pi.level_dbm(r["rssi"], r["snr"], self.rung), r["snr"])      # livello stimato (l'RSSI a 8 bit si ferma a -128 dBm: sotto si usa l'SNR)
                self.k_now = self.k_for(pi.RENDEZVOUS)
                self.t_hello = self.t - t0
                return
            rnd = yield ("rand",)
            yield ("wait", wait * (0.8 + 0.4 * rnd))
            wait = min(60.0, wait * 2)
            if self.t - t0 > 600.0:
                raise Failure("nessun incontro (HELLO senza risposta)")

    # ----- CQ di gruppo (30/11/2026) -----
    def alive(self):
        return [i for i, m in enumerate(self.members) if m["alive"]]

    def phase_hello_group(self):
        """HELLO CQ con n slot: ogni ricevitore risponde nel suo slot (CRC32 del nominativo e del giro). Si ripete per qualche giro finche' non arrivano nuovi partecipanti."""
        n, wait, t0, found, rnd_no, empty = self.group, 5.0, self.t, {}, 0, 0
        while True:
            opts = [fm.opt_dest("CQ"), fm.opt_slots(n, rnd_no % 256)] + ([fm.opt_group(list(found.keys())[:8])] if found else [])      # chi e' gia' stato sentito tace
            res = yield ("gexchange", enc_hello(self.sess, self.call, self.chip, self.mask(), pi.max_frame(10, self.chip), 100, opts=opts), T["HELLO"], 1, n)
            new = 0
            for slot, r in sorted(res, key=lambda x: x[0]):
                if r["call"].upper() not in found and len(found) < self.group:
                    found[r["call"].upper()] = r
                    new += 1
            rnd_no += 1
            empty = empty + 1 if new == 0 else 0
            if found and (empty >= 2 or rnd_no >= 8):          # due giri di fila senza novita': chi manca non c'e' (un giro vuoto puo' essere una collisione)
                break
            if not found:
                rnd = yield ("rand",)
                yield ("wait", wait * (0.8 + 0.4 * rnd))
                wait = min(60.0, wait * 2)
                if self.t - t0 > 600.0:
                    raise Failure("nessun incontro (HELLO senza risposta)")
        heard = list(found.values())
        self.cover = {r["call"].upper(): (self.lvl(r) if "rssi" in r else None) for r in heard}
        mask_all = 0xFFFF
        for r in heard:
            mask_all &= r["rung_mask"]
        if {r["chip"] for r in heard} != {self.chip}:
            mask_all &= ~(1 << 3)                   # l'SF6 non e' compatibile fra i due chip: R3 solo se sono tutti uguali
        allowed = [r for r in range(len(pi.RUNGS)) if lim.common_mask(self.chip, self.mask(), "SX1278" if any(x["chip"] == "SX1278" for x in heard) else "SX1262", mask_all) >> r & 1] or [pi.RENDEZVOUS]
        reps, rung_g = self.weighted_split(heard, allowed)
        self.outside = [r["call"].upper() for r in heard if r not in reps]
        chips = {r["chip"] for r in reps}
        mask = 0xFFFF
        for r in reps:
            mask &= r["rung_mask"]
        if chips != {self.chip}:
            mask &= ~(1 << 3)
        self.peer_chip = "SX1278" if "SX1278" in chips else "SX1262"        # il piu' restrittivo per la lunghezza dei frame
        self.caps = {"chip": self.peer_chip, "rung_mask": mask}
        ms = [(self.lvl(r), r["snr"]) for r in reps if "rssi" in r]
        if ms and rung_g is not None:
            self.hello_metrics = (pi.sensitivity_dbm(rung_g) + MARGIN_UP_DB, min(m[1] for m in ms))      # il gradino della media: la negoziazione parte da li'
        elif ms:
            self.hello_metrics = (min(m[0] for m in ms), min(m[1] for m in ms))
        self.members = [dict(call=r["call"], alive=True, silent=0, acked=[False] * self.npieces) for r in reps]
        self.k_now = self.k_for(pi.RENDEZVOUS)
        self.t_hello = self.t - t0

    # parametri della media ponderata (decisioni del 30/11/2026: pesi sul margine, dentro con almeno 6 dB, ritentativo alla migliore e alla peggiore)
    GROUP_WEIGHT = "debole"        # "margine": chi ha piu' margine pesa di piu' | "uguali" | "debole": chi ha meno margine pesa di piu' | "peggiore": decide la stazione piu' debole (prima versione del gruppo)
    GROUP_INSIDE_DB = 3.0          # margine minimo al gradino del gruppo per restare dentro
    RETRY_ALL = False              # False: solo migliore e peggiore fra le rimaste; True: tutte le rimaste, dalla migliore

    def lvl(self, r):
        """Livello ricevuto stimato (dBm) di una risposta all'HELLO sentita al gradino attuale (RSSI se non saturo, altrimenti SNR + rumore di fondo)."""
        return pi.level_dbm(r["rssi"], r["snr"], self.rung)

    def weighted_split(self, heard, allowed):
        """Media ponderata (decisione del 30/11/2026): per ogni gradino, dal piu' veloce, il margine medio del gruppo (RSSI meno sensibilita') pesato (di base sul margine:
        chi ha piu' margine pesa di piu'). Il gradino del gruppo e' il piu' veloce con media >= MARGIN_UP_DB; restano fuori le stazioni con meno di GROUP_INSIDE_DB di margine
        a quel gradino (si servono dopo). Senza misura (RSSI) nell'HELLO: tutte dentro. Ritorna (dentro, gradino)."""
        if not all("rssi" in r for r in heard):
            return heard, None
        chosen = allowed[-1]
        for rid in allowed:
            ms = [self.lvl(r) - pi.sensitivity_dbm(rid) for r in heard]
            if self.GROUP_WEIGHT == "uguali":
                ws = [1.0] * len(ms)
            elif self.GROUP_WEIGHT == "debole":
                ws = [1.0 / (max(m, 0.0) + 1.0) for m in ms]
            else:
                ws = [max(m, 0.0) + 1.0 for m in ms]
            if (min(ms) if self.GROUP_WEIGHT == "peggiore" else sum(w * m for w, m in zip(ws, ms)) / sum(ws)) >= MARGIN_UP_DB:
                chosen = rid
                break
        inside = [r for r in heard if self.lvl(r) - pi.sensitivity_dbm(chosen) >= self.GROUP_INSIDE_DB]
        if not inside:
            inside = [max(heard, key=self.lvl)]
        return inside, chosen

    def leftover(self):
        """Stazioni sentite che NON hanno completato (fuori dalla media, uscite o senza conferma del DONE), dalla copertura migliore alla peggiore: [(nominativo, RSSI)]."""
        out = [(c, self.cover.get(c)) for c in self.outside]
        for i, m in enumerate(self.members):
            if not (m["alive"] and i in self.done_got):
                out.append((m["call"].upper(), self.cover.get(m["call"].upper())))
        return sorted(out, key=lambda x: -(x[1] if x[1] is not None else -999))

    def retry_targets(self):
        """Le due stazioni da riprovare, nell'ordine: la copertura migliore e la peggiore fra quelle rimaste senza oggetto (una sola se ne resta una)."""
        lo = self.leftover()
        if self.RETRY_ALL:
            return lo
        return [] if not lo else ([lo[0]] if len(lo) == 1 else [lo[0], lo[-1]])

    def offer_group(self):
        """OFFER con l'elenco dei partecipanti (a R10, prima del cambio di gradino): chi e' nell'elenco risponde nel suo slot; chi non conferma esce dal gruppo."""
        crc_obj = zlib.crc32(self.obj) & 0xFFFFFFFF
        calls = [m["call"] for m in self.members]
        offer = enc_offer(self.sess, self.call, OBJ_BLOCK, len(self.obj), pi.PIECE, self.npieces, 0, 0, self.layer_ends, crc_obj, opts=[fm.opt_dest("CQ"), fm.opt_group(calls)])
        got = set()
        for attempt in range(4):
            res = yield ("gexchange", offer, T["ACCEPT"], 1, len(calls))
            before = len(got)
            got |= {slot for slot, r in res if slot < len(calls)}
            if len(got) == len(calls) or (got and len(got) == before):      # tutti, o nessuna novita': chi manca ha rifiutato o non sente
                break
        if not got:
            raise Failure("OFFER senza ACCEPT")
        for i, m in enumerate(self.members):
            m["alive"] = i in got
        self.offer_sent = True

    def merge_status(self, stl, k):
        """Unisce gli STATUS dei partecipanti (slot -> STATUS): ogni partecipante ha la sua mappa dei pezzi; un pezzo e' confermato se lo hanno TUTTI i partecipanti vivi.
        Ritorna un STATUS 'unito' (base, mappa, RSSI e SNR del piu' debole, perdita del peggiore) che il resto del protocollo legge come uno STATUS normale."""
        for slot, st in stl.items():
            a = self.members[slot]["acked"]
            for p in range(min(st["base"], self.npieces)):
                a[p] = True
            for i in range(64):
                if st["bitmap"] >> (63 - i) & 1:
                    for p in range(st["base"] + i * k, min(st["base"] + (i + 1) * k, self.npieces)):
                        a[p] = True
        alive = self.alive()
        allacked = [all(self.members[i]["acked"][p] for i in alive) for p in range(self.npieces)]
        base = 0
        while base < self.npieces and allacked[base]:
            base += 1
        bm = 0
        for i in range(64):
            lo = base + i * k
            if lo >= self.npieces:
                break
            if all(allacked[lo:lo + k]):
                bm |= 1 << (63 - i)
        return dict(base=base, bitmap=bm, rssi=min(s["rssi"] for s in stl.values()), snr=min(s["snr"] for s in stl.values()), level=min(pi.level_dbm(s["rssi"], s["snr"], self.rung) for s in stl.values()),
                    loss_pct=max(s["loss_pct"] for s in stl.values()), layers_done=min(s["layers_done"] for s in stl.values()))

    def probe(self):
        """Raffica di PROBE al gradino attuale; ritorna (ricevuti, attesi, rssi, snr) dal report, o None."""
        n = self.probes_r10 if self.rung <= pi.RENDEZVOUS else 4
        if self.group:
            res = yield ("gprobe", [enc_probe(self.sess, self.rung, i, n) for i in range(n)], len(self.members))
            reps = [r for slot, r in res if self.members[slot]["alive"]]
            if not reps:
                return None
            return min(r["received"] for r in reps), reps[0]["expected"], min(pi.level_dbm(r["rssi"], r["snr"], self.rung) for r in reps), min(r["snr"] for r in reps)     # il partecipante che sente meno decide
        rf = yield ("probe", [enc_probe(self.sess, self.rung, i, n) for i in range(n)])
        if rf is None:
            return None
        return rf["received"], rf["expected"], pi.level_dbm(rf["rssi"], rf["snr"], self.rung), rf["snr"]       # il livello stimato al posto dell'RSSI a 8 bit

    def switch(self, target):
        """MODE-SET (3 volte) al gradino attuale e MODE-ACK; poi entrambe passano al nuovo gradino. True se il mittente ha sentito l'ACK."""
        k = self.k_for(target)
        if self.group:
            acked = set()
            for rep in range(3):
                res = yield ("gmodeset", enc_mode_set(self.sess, target, k, rep), target, len(self.members))
                acked |= {slot for slot, r in res if self.members[slot]["alive"]}
                if acked >= set(self.alive()):
                    break
                yield ("wait", pi.frame_airtime_s(self.rung, 8) + 2 * GUARD_S)
            if not acked:
                return False
            for i in self.alive():
                if i not in acked:
                    self.members[i]["alive"] = False        # non ha confermato il cambio: resta indietro, fuori dal gruppo
            yield ("setrung", target)
            self.k_now = k
            yield ("wait", GUARD_S)
            return True
        start = self.rung
        for rep in range(3):
            ack = yield ("modeset", enc_mode_set(self.sess, target, k, rep), target)
            if ack is not None:
                yield ("setrung", target)
                self.k_now = k
                yield ("wait", GUARD_S)
                return True
            yield ("wait", pi.frame_airtime_s(self.rung, 8) + 2 * GUARD_S)
        # 17/12/2026: il ricevitore passa al nuovo gradino dopo aver mandato il MODE-ACK, sia che il mittente lo senta o no. Se SOLO l'ACK si e' perso, le ripetizioni al gradino vecchio non le sente piu' nessuno e la
        # ricerca costa 30 s o piu' (un ACK perso: +37 s; tre: +260 s). Dopo le tre ripetizioni di sempre se ne prova UNA al gradino nuovo: se il ricevitore c'e' gia', rimanda l'ACK e si continua senza ricerca.
        # (La terza ripetizione resta al gradino vecchio: sostituirla farebbe perdere i casi in cui e' il MODE-SET a non essere stato sentito.)
        if SWITCH_QUARTA_AL_NUOVO and target != start:
            yield ("setrung", target)
            ack = yield ("modeset", enc_mode_set(self.sess, target, k, 2), target)
            if ack is not None:
                self.k_now = k
                yield ("wait", GUARD_S)
                return True
            if self.rung == target and not self.lost:
                yield ("setrung", start)        # nessuna risposta nemmeno al gradino nuovo: si torna dov'eravamo (se il collegamento e' gia' in ricerca, il gradino lo decide lei)
        return False

    def resync(self):
        """Dopo un cambio non confermato o un silenzio le due stazioni possono stare su gradini diversi: il mittente aspetta di essere in ricerca
        come il ricevitore, poi manda HELLO al gradino del calendario in cui si trova finche' il ricevitore risponde."""
        if self.group:
            raise Failure("collegamento perso (la ricerca a calendario non e' ancora prevista per il gruppo)")
        yield ("note", f"disallineamento o silenzio (S=R{self.rung}): ricerca")
        t0 = self.t
        yield ("holdclear",)
        if self.ricerca != "calendario":
            yield ("legacy",)
            self.k_now = self.k_for(pi.RENDEZVOUS)
            return
        while not self.lost:                      # il mittente entra in ricerca con lo stesso timer del ricevitore
            yield ("wait", 1.0)
        while True:
            r = yield ("exchange", self.hello_frame(), T["HELLO"], 1)
            if r is not None:
                self.k_now = self.k_for(self.rung)
                if "rssi" in r:                  # come il C++ (13-14/12/2026, «dopo la ricerca si rinegozia il gradino»): la misura della risposta all'HELLO alimenta la negoziazione, che riparte
                    self.hello_metrics = (pi.level_dbm(r["rssi"], r["snr"], self.rung), r["snr"])
                yield ("note", f"ritrovati a R{self.rung} dopo {self.t - t0:.0f} s")
                return
            rnd = yield ("rand",)
            yield ("wait", pi.frame_airtime_s(self.rung, 25) * (1.0 + rnd))
            if self.t - t0 > max(GIVE_UP_S, 3.0 * sum(scan_dwell_s(r) for r in self.scan_order())):   # tre giri del calendario
                raise Failure("collegamento perso (la ricerca non ha ritrovato la stazione)")

    @staticmethod
    def predicted_best(prx_est, allowed, margin):
        """Il gradino piu' veloce con il margine richiesto; se nessuno lo ha, con 3 dB; se neppure, il piu' lento ammesso."""
        for m in (margin, 3.0):
            for r in allowed:
                if prx_est - pi.sensitivity_dbm(r) >= m:
                    return r
        return allowed[-1]

    def negotiate(self):
        """Dal gradino attuale cerca il gradino migliore: misura (PROBE), propone (MODE-SET), verifica (PROBE) e scende se non regge."""
        allowed = self.allowed()
        if self.just_reconnected:
            self.just_reconnected = False
            return
        fails = 0
        for attempt in range(8):
            if self.hello_metrics is not None:           # la misura e' gia' arrivata con la risposta all'HELLO: niente raffica
                rs, sn = self.hello_metrics
                self.hello_metrics = None
                m = (1, 1, rs, sn)
            else:
                m = yield from self.probe()
            if m is None:
                fails += 1
                if fails >= 2:
                    yield from self.resync()
                    fails = 0
                else:
                    yield ("wait", 5.0)
                continue
            rec, exp, rssi, snr = m              # "rssi" e' il livello stimato (dBm)
            self.rssi_est = rssi
            target = self.predicted_best(rssi, allowed, MARGIN_UP_DB)
            if target == self.rung:
                return
            if target > self.rung and rec >= PROBE_OK * exp:
                return       # il gradino attuale ha appena dimostrato di funzionare (>= 90 % delle prove): non si scende senza motivo
            ok = yield from self.switch(target)
            if not ok:
                yield from self.resync()
                continue
            # verifica al nuovo gradino, scendendo se serve
            while True:
                m2 = yield from self.probe()
                if m2 is not None and m2[0] >= PROBE_OK * m2[1]:
                    return
                slower = [r for r in allowed if r > self.rung]
                if not slower:
                    return
                ok2 = yield from self.switch(slower[0])
                if not ok2:
                    yield from self.resync()
                    break
        raise Failure("negoziazione del gradino non riuscita")

    def target_layers(self, acked_prefix_pieces):
        """Quanti livelli stanno nel budget di tempo, con il gradino attuale: il primo e' obbligatorio. Ritorna l'indice dell'ultimo livello."""
        elapsed = self.t - self.t_transfer0
        best = 0
        for i, e in enumerate(self.layer_ends):
            remaining = max(0, e - acked_prefix_pieces) * pi.PIECE
            est = pi.estimate_seconds(remaining, self.rung, self.chip) if remaining else 0.0
            if elapsed + est <= self.budget:
                best = i
        return best

    def step_down(self):
        slower = [r for r in self.allowed() if r > self.rung]
        if not slower:
            return True   # gia' al piu' lento ammesso
        ok = yield from self.switch(slower[0])
        return ok

    def phase_transfer(self):
        crc_obj = zlib.crc32(self.obj) & 0xFFFFFFFF
        offer = enc_offer(self.sess, self.call, OBJ_BLOCK, len(self.obj), pi.PIECE, self.npieces, 0, 0, self.layer_ends, crc_obj, opts=self.offer_opts)
        acc = None
        if not self.offer_sent:
            for attempt in range(4):
                acc = yield ("exchange", offer, T["ACCEPT"], 2)
                if acc is not None:
                    break
                yield from self.resync()
                yield from self.negotiate()
            if acc is None:
                raise Failure("OFFER senza ACCEPT")
        self.t_transfer0 = self.t
        # il primo livello deve entrare nel budget al gradino migliore che la misura lascia sperare (margine 3 dB): una sola misura e' rumorosa,
        # e dopo le prime finestre il mittente puo' ancora salire di gradino
        rid_best = min(self.rung, self.predicted_best(self.rssi_est, self.allowed(), 3.0)) if self.rssi_est is not None else self.rung
        est0 = pi.estimate_seconds(self.layer_ends[0] * pi.PIECE, rid_best, self.chip)
        if est0 > self.budget:
            yield ("burst", [enc_abort(self.sess, 1)])
            raise Failure(f"il primo livello non entra nel budget (stima {pi.fmt_time(est0)} contro {pi.fmt_time(self.budget)})")
        acked = [False] * self.npieces
        frontier = 0
        good_windows = 0
        up_block = 0
        last_progress = self.t
        while True:
            base = 0
            while base < self.npieces and acked[base]:
                base += 1
            tl = self.target_layers(base)
            end = self.layer_ends[tl]
            if base >= end:
                break
            k = self.k_now
            # finestra: prima i pezzi non confermati gia' inviati, poi i nuovi, fino a `window` frame
            todo, retx_set = [], set()
            for p in range(base, min(frontier, end)):
                if not acked[p]:
                    todo.append(p)
                    retx_set.add(p)
            p = max(frontier, base)
            while p < end and len(todo) < self.window * k:
                todo.append(p)
                p += 1
            frames, run = [], []
            for p in todo:
                if run and (p != run[-1] + 1 or len(run) >= k):
                    frames.append(run)
                    run = []
                run.append(p)
            if run:
                frames.append(run)
            frames = frames[:self.window]
            wire = []
            for fi, run in enumerate(frames):
                payload = self.obj[run[0] * pi.PIECE:(run[-1] + 1) * pi.PIECE]
                fl = (F_LAST_WINDOW if fi == len(frames) - 1 else 0) | (F_RETX if run[0] in retx_set else 0)
                if run[-1] + 1 in self.layer_ends:
                    fl |= F_LAYER_END
                if run[-1] + 1 == self.npieces:
                    fl |= F_LAST_OBJECT
                wire.append(enc_data(self.sess, run[0], payload, fl, widx=fi))
                frontier = max(frontier, run[-1] + 1)
            yield ("burst", wire)
            # il ricevitore manda lo STATUS dopo l'ultimo frame, o (a timer) se ne ha sentito qualcuno
            st = None
            stl = {}
            for attempt in range(STATUS_RETRIES):
                if self.group:
                    res = yield ("gstatus", len(self.members))
                    for slot, r in res:
                        if self.members[slot]["alive"]:
                            stl[slot] = r
                    st = self.merge_status(stl, k) if stl else None
                else:
                    st = yield ("status",)
                if st is not None:
                    break
                # STATUS perso o nessun frame sentito: il mittente ripete l'ultimo frame con il flag di ultima finestra
                yield ("wait", pi.frame_airtime_s(self.rung, 20) + GUARD_S)
                last = frames[-1]
                payload = self.obj[last[0] * pi.PIECE:(last[-1] + 1) * pi.PIECE]
                yield ("burst", [enc_data(self.sess, last[0], payload, F_LAST_WINDOW | F_RETX, widx=len(frames) - 1)])
            if st is None:
                yield ("note", "nessun STATUS: scendo di un gradino")
                ok = yield from self.step_down()
                if not ok:
                    yield from self.resync()
                    yield from self.negotiate()
                good_windows = 0
                if self.t - last_progress > self.give_up():
                    raise Failure("collegamento perso (nessun progresso)")
                continue
            if self.group:                      # chi non risponde per 3 finestre di fila esce dal gruppo
                for i in self.alive():
                    m = self.members[i]
                    m["silent"] = 0 if i in stl else m["silent"] + 1
                    if m["silent"] >= 3:
                        m["alive"] = False
                        yield ("note", f"{m['call']} non risponde da 3 finestre: fuori dal gruppo")
                if not self.alive():
                    raise Failure("nessun partecipante rimasto nel gruppo")
                st = self.merge_status(stl, k)  # senza i partecipanti usciti
            # il mittente aggiorna cio' che sa dallo STATUS
            if "level" not in st:
                st["level"] = pi.level_dbm(st["rssi"], st["snr"], self.rung)
            self.rssi_est = st["level"]
            for pidx in range(min(st["base"], self.npieces)):
                if not acked[pidx]:
                    acked[pidx] = True
                    last_progress = self.t
            for i in range(64):
                if st["bitmap"] >> (63 - i) & 1:
                    lo = st["base"] + i * k
                    for pidx in range(lo, min(lo + k, self.npieces)):
                        if not acked[pidx]:
                            acked[pidx] = True
                            last_progress = self.t
            loss = st["loss_pct"] / 100.0
            if loss > LOSS_DOWN:
                good_windows = 0
                yield ("note", f"perdita {loss * 100:.0f} % > {LOSS_DOWN * 100:.0f} %: scendo")
                ok = yield from self.step_down()
                if not ok:
                    yield from self.resync()
                    yield from self.negotiate()
            elif loss < LOSS_UP:
                good_windows += 1
                if good_windows >= UP_WINDOWS and up_block <= 0:
                    good_windows = 0
                    faster = [r for r in self.allowed() if r < self.rung]
                    if faster:
                        cand = faster[-1]
                        if st["level"] - pi.sensitivity_dbm(cand) >= MARGIN_UP_DB:
                            old = self.rung
                            yield ("note", f"{UP_WINDOWS} finestre buone: provo R{cand}")
                            ok = yield from self.switch(cand)
                            if ok:
                                m = yield from self.probe()
                                if m is None or m[0] < PROBE_OK * m[1]:
                                    yield ("note", "verifica fallita: torno indietro")
                                    back = yield from self.switch(old)
                                    if not back:
                                        yield from self.resync()
                                        yield from self.negotiate()
                                    up_block = 5
                            else:
                                yield from self.resync()
                                yield from self.negotiate()
                                up_block = 5
                up_block -= 1
            else:
                good_windows = 0
                up_block -= 1
            if self.t - last_progress > self.give_up():
                raise Failure("collegamento perso (nessun progresso)")
        # DONE con il CRC dei byte consegnati (fino alla fine dell'ultimo livello completo)
        li = sum(1 for e in self.layer_ends if base >= e)
        end_p = self.layer_ends[li - 1]
        nbytes = min(len(self.obj), end_p * pi.PIECE)
        done = enc_done(self.sess, self.call, li, nbytes, zlib.crc32(self.obj[:nbytes]) & 0xFFFFFFFF)
        if self.group:
            got = set()
            for attempt in range(4):
                res = yield ("gexchange", done, T["STATUS"], 1, len(self.members))
                got |= {slot for slot, r in res if self.members[slot]["alive"]}
                if got >= set(self.alive()):
                    break
            self.done_got = set(got)
            rf = True if got else None
        else:
            rf = yield ("exchange", done, T["STATUS"], 4)
        if rf is None:
            raise Failure("DONE non confermato")         # il mittente non sa se il ricevitore ha sentito il DONE: lo dichiara non confermato
        self.result = (li, nbytes)
