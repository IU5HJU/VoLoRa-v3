#!/usr/bin/env python3
"""Testi predeterminati del mobile (tools/testi.py) e frame TESTO 14/12 (tools/frame_mesh.py); tipi di oggetto testo e voce (tools/img_frames.py)."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import frame_mesh as fm  # noqa: E402
import img_frames as imf  # noqa: E402
import testi as tt  # noqa: E402

fails = 0


def check(c, msg):
    global fails
    print(("ok: " if c else "FALLITO: ") + msg)
    if not c:
        fails += 1


check(fm.valid_text("Arrivo tra 10 minuti") and fm.valid_text("x" * 150), "testi validi")
check(not fm.valid_text("") and not fm.valid_text("x" * 151) and not fm.valid_text("a{b") and not fm.valid_text("caffè") and not fm.valid_text("a\nb"), "testi non validi: vuoto, oltre 150, graffe, accenti, a capo")
b = fm.enc_testo("IU5HJU", {"loc": "JN53ml"}, 9, "Arrivo tra 10 minuti")
d = fm.decode(b)
check(d["nome"] == "TESTO" and d["call"] == "IU5HJU" and d["pos"] == {"loc": "JN53ml"} and d["ident"] == 9 and d["text"] == "Arrivo tra 10 minuti", "frame TESTO: giro di codifica e decodifica")
check(len(fm.enc_testo("IU5HJU", {"lat": 43.7, "lon": 11.2}, 0, "x" * 150)) == 167, "il frame piu' lungo e' di 167 byte")
check(fm.decode(b[:-1]) is None and fm.decode(b + b"x") is None, "lunghezza sbagliata: scartato")
try:
    fm.enc_testo("IU5HJU", {"loc": "JN53ml"}, 0, "a{b")
    check(False, "testo con graffe accettato")
except ValueError:
    check(True, "testo con graffe rifiutato")
# posizione sempre presente: il frame non ha una versione senza posizione
check(len(fm.enc_testo("IU5HJU", {"loc": "JN53ml"}, 0, "ok")) == 19, "il frame porta sempre la posizione (7 byte)")
# tipi di oggetto
check(imf.OBJ_BLOCK == 0 and imf.OBJ_TEXT == 2 and imf.OBJ_VOICE == 3, "tipi di oggetto: blocco 0, testo 2, voce 3")
o = imf.decode(imf.enc_offer(1, "IU5HJU", imf.OBJ_TEXT, 40, 16, 3, 0, 0, [3], 0x1234))
check(o["objtype"] == imf.OBJ_TEXT, "OFFER di un testo libero: tipo oggetto 2")
# cinque testi
p = tt.PresetTexts()
check(p.set(1, "Arrivo tra 10 minuti") and p.get(1) == "Arrivo tra 10 minuti" and p.count() == 1, "TEXT1 impostato")
check(not p.set(6, "ok") and not p.set(0, "ok") and not p.set(2, "x" * 151) and p.count() == 1, "posti 0 e 6 e testi non validi rifiutati")
check(p.set(1, "NONE") and p.get(1) == "" and p.count() == 0, "NONE svuota il posto")
# doppia copia e scarto
check(tt.send_schedule(10.0) == [10.0, 11.0], "doppia copia a un secondo")
dd = tt.TextDedupe()
check(not dd.is_copy("IU5HJU", 1, 0.0) and dd.is_copy("iu5hju", 1, 1.0), "la seconda copia (stesso nominativo e identificativo) e' scartata")
check(not dd.is_copy("IU5HJU", 2, 5.0), "un altro invio (identificativo diverso) passa")
check(not dd.is_copy("IU5HJU", 1, 100.0), "dopo 60 s lo stesso identificativo e' un nuovo invio")
print("tutte le prove passate" if not fails else "%d prove fallite" % fails)
sys.exit(1 if fails else 0)
