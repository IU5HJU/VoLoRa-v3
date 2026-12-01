#!/usr/bin/env python3
"""Il nodo che esegue i comandi del SYSOP V3 (02/12/2026): riferimento Python di firmware/v3/src/sysop.h. Stessi codici, parametri, esiti e dati della V2 per i comandi 1-7, piu' i comandi V3.
Il nodo ignora in silenzio chi non e' il sysop configurato o ha una firma non valida; con firma valida e contatore troppo basso risponde esito 4 con l'ultimo contatore accettato.
Dati della risposta a STATO (come la V2): byte 3 = 1 se la TX e' spenta, byte 2 = potenza in dBm, byte 1-0 = minuti che restano allo spegnimento a tempo (0xFFFF = senza scadenza).
Dati di STATO_ESTESO: byte 3 = flag (bit 0 blocco in v2, bit 1 TX spenta), byte 2 = gradino di rendez-vous, byte 1-0 = incertezza dell'orologio in ms (0xFFFF = senza ora)."""
import frame_mesh as fm


class SysopNode:
    def __init__(self, key, sysop_call, node_call="IZ5NODO"):
        self.key, self.sysop, self.node = key, sysop_call.upper(), node_call
        self.last_counter = 0
        self.tx_off, self.off_until = False, None          # secondi (tempo del nodo) a cui si riaccende; None = senza scadenza
        self.power = 17
        self.lock_v2, self.wait_min, self.force = False, 15, 0
        self.freq_khz, self.rung = 433700, 10
        self.ident = "Ripetitore VoLoRa"
        self.texts = [""] * 5
        self.clock_sigma = 0xFFFF
        self.events = []                                    # azioni verso l'hardware: ("riavvia",), ("identifica",), ("potenza", dbm), ("freq", khz), ("gradino", r)

    def _remaining_min(self, now):
        if not self.tx_off:
            return 0
        if self.off_until is None:
            return 0xFFFF
        return max(0, -(-int(self.off_until - now) // 60)) if self.off_until > now else 0

    def tick(self, now):
        if self.tx_off and self.off_until is not None and now >= self.off_until:
            self.tx_off, self.off_until = False, None

    def _risp(self, cmd, esito, counter, dati, was_off_before):
        if self.tx_off and not (cmd == fm.SYSOP_SPEGNI or cmd == fm.SYSOP_SPEGNI_A_TEMPO) and was_off_before:
            return None                                     # a TX spenta le risposte non si trasmettono
        return fm.enc_sysop_risp(self.key, self.node, cmd, esito, counter, dati)

    def handle(self, frame, now):
        """Ritorna il frame di risposta o None."""
        self.tick(now)
        d = fm.decode(frame)
        if d is None or d["nome"] not in ("SYSOP", "SYSOP_TESTO"):
            return None
        if d["call"].upper() != self.sysop:
            return None
        if d["nome"] == "SYSOP_TESTO":
            v = fm.verify_sysop_testo(self.key, frame, 0)
            if v is None:
                return None
            return self._testo(v, now)
        # firma valida (contatore a parte)
        v = fm.verify_sysop(self.key, frame, -1)
        if v is None:
            return None
        off_before = self.tx_off
        if v["counter"] <= self.last_counter:
            return self._risp(v["cmd"], fm.SYSOP_ESITO_CONTATORE, self.last_counter, 0, off_before)
        self.last_counter = v["counter"]
        cmd, arg = v["cmd"], v["arg"]
        esito, dati = fm.SYSOP_ESITO_OK, 0
        known = cmd in (1, 2, 3, 4, 5, 6, 7, 16, 17, 18, 19, 20, 21, 22)
        if not known:
            esito = fm.SYSOP_ESITO_SCONOSCIUTO
        elif not fm.sysop_param_ok(cmd, arg):
            esito = fm.SYSOP_ESITO_PARAM
        elif cmd == fm.SYSOP_SPEGNI:
            self.tx_off, self.off_until = True, None
        elif cmd == fm.SYSOP_RIACCENDI:
            self.tx_off, self.off_until = False, None
        elif cmd == fm.SYSOP_SPEGNI_A_TEMPO:
            self.tx_off, self.off_until = True, now + arg * 60
        elif cmd == fm.SYSOP_RIAVVIA:
            self.events.append(("riavvia",))
        elif cmd == fm.SYSOP_IDENTIFICA:
            self.events.append(("identifica",))
        elif cmd == fm.SYSOP_POTENZA:
            self.power = arg
            self.events.append(("potenza", arg))
        elif cmd == fm.SYSOP_LOCK_V2:
            self.lock_v2 = True
        elif cmd == fm.SYSOP_UNLOCK:
            self.lock_v2 = False
        elif cmd == fm.SYSOP_SET_ATTESA:
            self.wait_min = arg
        elif cmd == fm.SYSOP_SET_FORZA_V3:
            self.force = arg
        elif cmd == fm.SYSOP_FREQ_V3:
            self.freq_khz = fm.SYSOP_FREQ_BASE_KHZ + arg * fm.SYSOP_FREQ_PASSO_KHZ
            self.events.append(("freq", self.freq_khz))
        elif cmd == fm.SYSOP_GRADINO_V3:
            self.rung = arg
            self.events.append(("gradino", arg))
        if esito != fm.SYSOP_ESITO_OK:
            pass
        elif cmd == fm.SYSOP_STATO:
            dati = (int(self.tx_off) << 24) | (self.power << 16) | self._remaining_min(now)
        elif cmd == fm.SYSOP_STATO_ESTESO:
            dati = ((int(self.lock_v2) | int(self.tx_off) << 1) << 24) | (self.rung << 16) | (self.clock_sigma & 0xFFFF)
        return self._risp(cmd, esito, v["counter"], dati, off_before)

    def _testo(self, v, now):
        off_before = self.tx_off
        if v["counter"] <= self.last_counter:
            return self._risp(23, fm.SYSOP_ESITO_CONTATORE, self.last_counter, 0, off_before)
        self.last_counter = v["counter"]
        if v["slot"] == 0:
            self.ident = v["text"]
        else:
            self.texts[v["slot"] - 1] = v["text"]
        return self._risp(23, fm.SYSOP_ESITO_OK, v["counter"], v["slot"], off_before)
