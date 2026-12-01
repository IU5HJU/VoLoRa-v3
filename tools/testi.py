#!/usr/bin/env python3
"""Testi predeterminati del dispositivo mobile (02/12/2026): cinque testi a campo libero impostabili dalle pagine di configurazione (come TEXT1...TEXT5 della V2), la doppia copia e lo scarto
della seconda copia. Riferimento Python di firmware/v3/src/texts.h. I messaggi del SYSOP (modo 5 della V2) NON passano di qui: restano com'erano, con la loro firma."""
import frame_mesh as fm

SLOTS = 5
REPEAT_GAP_S = 1.0           # come kTextRepeatGapMs della V2: la seconda copia parte un secondo dopo la prima
DEDUPE_N = 8                 # ultimi invii ricordati
DEDUPE_S = 60.0              # per tanti secondi la stessa coppia (nominativo, identificativo) e' una copia


class PresetTexts:
    def __init__(self):
        self.t = [""] * SLOTS

    def set(self, n, text):
        """n = 1..5. 'NONE' svuota il posto. True se accettato (stessa validita' della V2)."""
        if not 1 <= n <= SLOTS:
            return False
        if text == "NONE":
            self.t[n - 1] = ""
            return True
        if not fm.valid_text(text):
            return False
        self.t[n - 1] = text
        return True

    def get(self, n):
        return self.t[n - 1] if 1 <= n <= SLOTS else ""

    def count(self):
        return sum(1 for x in self.t if x)


class TextDedupe:
    def __init__(self):
        self.seen_list = []          # (nominativo maiuscolo, identificativo, tempo)

    def is_copy(self, call, ident, now):
        """True se e' la seconda copia di un testo gia' ricevuto; altrimenti lo ricorda e ritorna False."""
        c = call.upper()
        self.seen_list = [e for e in self.seen_list if now - e[2] <= DEDUPE_S][-(DEDUPE_N - 1):] if self.seen_list else []
        if any(e[0] == c and e[1] == ident for e in self.seen_list):
            return True
        self.seen_list.append((c, ident, now))
        return False


def send_schedule(t0):
    """Istanti di partenza delle due copie di un invio che comincia a t0 (CAD prima di ogni PTT la fa la radio)."""
    return [t0, t0 + REPEAT_GAP_S]
