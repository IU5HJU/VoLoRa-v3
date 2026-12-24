#!/usr/bin/env python3
"""Prova del riferimento Python dei messaggi di testo della chat: tools/frame_mesh.py enc_msg / enc_msg_ack / decode (STUDIO del 22/12/2026, docs/messaggi-testo-v3.md).
Controlla: andata e ritorno, accenti e UTF-8, i limiti (140 byte), CQ senza ACK e senza via nodo, i flag, i frame rovinati e la deduplicazione delle copie (stesso mittente e identificativo)."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools"))
import frame_mesh as fm
import testi

fails = 0
def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c: fails += 1

POS = {"loc": "JN53kt"}
t = "Ciao, sono già arrivato: è tutto ok \u20ac"
r = fm.enc_msg("IU5HJU", "IZ5FSN", POS, 7, t, ack=True, rung="R5")
d = fm.decode(r)
check(d and d["nome"] == "MSG" and d["text"] == t and d["frm"] == "IU5HJU" and d["to"] == "IZ5FSN" and d["ack"] and d["rung"] == "R5" and d["via"] is None and d["ident"] == 7, "andata e ritorno con accenti e simbolo dell'euro")
check(len(r) == 23 + 1 + len(t.encode("utf-8")), "lunghezza del frame: 23 byte di intestazione e campi + 1 di lunghezza + testo (%d)" % len(r))
c = fm.decode(fm.enc_msg("IU5HJU", "CQ", POS, 9, "CQ a tutti"))
check(c and c["to"] == "CQ" and not c["ack"] and c["rung"] == "R10", "CQ: nessun ACK, gradino di partenza R10")
try: fm.enc_msg("IU5HJU", "CQ", POS, 1, "x", ack=True); ok = False
except ValueError: ok = True
check(ok, "un CQ rifiuta l'ACK")
cv = fm.decode(fm.enc_msg("IU5HJU", "CQ", POS, 1, "x", via="IU5SEK/N"))
check(cv and cv["to"] == "CQ" and cv["via"] == "IU5SEK/N" and not cv["ack"], "un CQ PUO' andare via nodo (decisione dell'autore, 25/12/2026): i nodi lo ridistribuiscono")
v = fm.decode(fm.enc_msg("IU5HJU", "IZ5FSN", POS, 1, "via nodo", ack=True, via="IU5SEK/N", rung="R11"))
check(v and v["via"] == "IU5SEK/N" and v["rung"] == "R11", "via nodo: il nodo e il gradino R11 viaggiano nel frame")
check(fm.valid_msg_text("x" * 140) and not fm.valid_msg_text("x" * 141) and not fm.valid_msg_text("") and fm.valid_msg_text("a\nb"), "limite di 140 byte e a capo ammesso")
check(fm.valid_msg_text("\u00e8" * 70) and not fm.valid_msg_text("\u00e8" * 71), "il limite e' in BYTE, non in caratteri (70 «è» = 140 byte)")
check(not fm.valid_msg_text("a\x07b") and not fm.valid_msg_text("a\x7fb") and not fm.valid_msg_text("a\x85b"), "controlli C0, DEL e C1 rifiutati")
check(not fm.valid_msg_bytes(b"\xc0\x80") and not fm.valid_msg_bytes(b"\xed\xa0\x80") and not fm.valid_msg_bytes(b"\xf4\x90\x80\x80") and fm.valid_msg_bytes("\U0001F600".encode()), "UTF-8 malformato rifiutato, emoji valida")
a = fm.decode(fm.enc_msg_ack("IZ5FSN", "IU5HJU", 7, fm.MSG_HEARD["R5"] | fm.MSG_HEARD["R10"], -63, 9))
check(a and a["nome"] == "MSG_ACK" and a["heard"] == 3 and a["rssi"] == -63 and a["snr"] == 9 and a["ident"] == 7, "ACK: gradini sentiti R5+R10, RSSI e SNR")
check(len(fm.enc_msg_ack("A", "B", 0, 1, 0, 0)) == 18, "l'ACK e' di 18 byte")
check(fm.decode(r[:-1]) is None and fm.decode(r + b"x") is None, "frame troncato o con byte in piu' rifiutato")
bad = bytearray(r); bad[22] |= 0x10
check(fm.decode(bytes(bad)) is None, "bit di riserva dei flag diversi da zero: rifiutato")
bad = bytearray(r); bad[22] |= 0x0C
check(fm.decode(bytes(bad)) is None, "gradino 3 (riservato): rifiutato")
# modo compatibile MeshCom (22/12/2026): ASCII stampabile, 150 caratteri, senza graffe
mc = fm.decode(fm.enc_msg("IU5HJU", "IZ5FSN", POS, 3, "x" * 150, ack=True, meshcom=True))
check(mc and mc["meshcom"] and len(mc["text"]) == 150 and mc["ack"], "MeshCom: 150 caratteri ASCII passano (il modo normale si ferma a 140 byte)")
for bad_t, why in (("x" * 151, "151 caratteri"), ("ciao \u00e8", "accento"), ("a{b}", "graffe"), ("a\nb", "a capo")):
    try: fm.enc_msg("IU5HJU", "CQ", POS, 1, bad_t, meshcom=True); ok = False
    except ValueError: ok = True
    check(ok, "MeshCom rifiuta %s" % why)
check(not fm.decode(fm.enc_msg("A", "B", POS, 1, "x", meshcom=False))["meshcom"], "senza la spunta il flag MeshCom e' spento")
bad2 = bytearray(fm.enc_msg("IU5HJU", "IZ5FSN", POS, 3, "ciao \u00e8", meshcom=False)); bad2[22] |= fm.MSG_F_MESHCOM
check(fm.decode(bytes(bad2)) is None, "un frame con la spunta MeshCom ma testo non ASCII e' rifiutato")
# copie: stesso mittente e identificativo entro 60 s = la seconda copia
dd = testi.TextDedupe()
check(not dd.is_copy("IU5HJU", 7, 0.0) and dd.is_copy("IU5HJU", 7, 1.0) and not dd.is_copy("IU5HJU", 8, 2.0), "la seconda copia (stesso mittente e identificativo) si scarta, un altro identificativo no")
# secondo ACK (telefono, 25/12/2026): bit 3 del byte dei gradini, gli altri bit alti restano zero
fa = fm.enc_msg_ack("IZ5FSN", "IU5HJU", 7, 2, -50, 9, phone=True)
check(fa[15] == 0x0A and len(fa) == 18, "MSG_ACK con il bit del telefono: byte dei gradini 0x0A")
check(fm.enc_msg_ack("IZ5FSN", "IU5HJU", 7, 2, -50, 9)[15] == 2, "senza telefono il frame e' identico a prima")
# OBJ_PHONE 14/17 (25/12/2026): il telefono del destinatario ha salvato l'immagine con questo CRC
fo = fm.enc_obj_phone("IZ5FSN", "IU5HJU", 0xE1B1C89C)
check(len(fo) == 18 and fo[1] == 17 and fo[14:] == bytes.fromhex("e1b1c89c"), "OBJ_PHONE: 18 byte, sottotipo 17, CRC big endian")
dd2 = fm.decode(fo); check(dd2 and dd2["nome"] == "OBJ_PHONE" and dd2["frm"] == "IZ5FSN" and dd2["crc"] == 0xE1B1C89C, "OBJ_PHONE si decodifica")
# net (25/12/2026): nibble alto dell'ACK del nodo
an = fm.decode(fm.enc_msg_ack("IU5HJU/N", "IU5HJU", 9, 2, -60, 8, net=4))
check(an and an["net"] == 4 and an["heard"] == 2 and not an["phone"], "MSG_ACK con net: fascia 4 (fino a 3 ore) nel nibble alto")
a0 = fm.decode(fm.enc_msg_ack("IZ5FSN", "IU5HJU", 9, 1, -60, 8, phone=True))
check(a0 and a0["net"] == 0 and a0["phone"], "senza net il nibble e' zero e il bit telefono resta")
try: fm.enc_msg_ack("IZ5FSN", "IU5HJU", 9, 1, -60, 8, net=16); ok = False
except ValueError: ok = True
check(ok, "net oltre 15 rifiutato")
print("TUTTE LE PROVE PASSATE" if not fails else "FALLITE: %d" % fails)
sys.exit(1 if fails else 0)
