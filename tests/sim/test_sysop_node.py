#!/usr/bin/env python3
"""Il nodo che esegue i comandi SYSOP V3 (tools/sysop_node.py): codici 1-7 come nella V2 (parametri, esiti, dati), comandi V3, contatore, TX spenta, testi da remoto."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import frame_mesh as fm  # noqa: E402
import sysop_node as sn  # noqa: E402

fails = 0


def check(c, msg):
    global fails
    print(("ok: " if c else "FALLITO: ") + msg)
    if not c:
        fails += 1


key = bytes(range(16))
n = sn.SysopNode(key, "IU5HJU")
ctr = [0]


def cmd(code, arg=0, now=0.0, call="IU5HJU"):
    ctr[0] += 1
    r = n.handle(fm.enc_sysop(key, call, code, arg, ctr[0]), now)
    return fm.verify_sysop_risp(key, r) if r else None


r = cmd(fm.SYSOP_STATO)
check(r and r["esito"] == 0 and r["dati"] == (0 << 24 | 17 << 16 | 0) and r["counter"] == ctr[0] and r["call"] == "IZ5NODO", "STATO: TX accesa, 17 dBm, nessuna scadenza (dati come la V2)")
r = cmd(fm.SYSOP_POTENZA, 10)
check(r and r["esito"] == 0 and n.power == 10 and ("potenza", 10) in n.events, "POTENZA 10 dBm: eseguita e girata all'hardware")
check(cmd(fm.SYSOP_POTENZA, 18)["esito"] == fm.SYSOP_ESITO_PARAM and n.power == 10, "POTENZA 18 dBm: parametro fuori limiti (esito 1), invariata")
check(cmd(99)["esito"] == fm.SYSOP_ESITO_SCONOSCIUTO, "comando sconosciuto: esito 2")
r = cmd(fm.SYSOP_SPEGNI_A_TEMPO, 10, now=100.0)
check(r and r["esito"] == 0 and n.tx_off, "SPEGNI A TEMPO 10 minuti: la risposta al comando che spegne si trasmette")
check(cmd(fm.SYSOP_STATO, now=130.0) is None, "a TX spenta le risposte non si trasmettono")
check(not n.handle(fm.enc_sysop(key, "IU5HJU", fm.SYSOP_RIACCENDI, 0, ctr[0] + 1), 140.0) is None and not n.tx_off, "RIACCENDI: la TX torna in servizio e risponde")
ctr[0] += 1
r = cmd(fm.SYSOP_SPEGNI_A_TEMPO, 2, now=200.0)
r = cmd(fm.SYSOP_RIACCENDI, 0, now=210.0)
r = cmd(fm.SYSOP_SPEGNI_A_TEMPO, 2, now=300.0)
check(n.tx_off and cmd(fm.SYSOP_STATO, now=420.0)["dati"] >> 24 == 0, "dopo 2 minuti la TX si riaccende da sola")
# contatore, firma, nominativo
old = fm.enc_sysop(key, "IU5HJU", fm.SYSOP_STATO, 0, 1)
r = fm.verify_sysop_risp(key, n.handle(old, 500.0))
check(r and r["esito"] == fm.SYSOP_ESITO_CONTATORE and r["counter"] == n.last_counter, "contatore troppo basso con firma valida: esito 4 e ultimo contatore accettato")
check(n.handle(fm.enc_sysop(bytes(16), "IU5HJU", fm.SYSOP_STATO, 0, 999), 500.0) is None, "firma sbagliata: nessuna risposta")
check(n.handle(fm.enc_sysop(key, "IK5XYZ", fm.SYSOP_STATO, 0, 999), 500.0) is None, "un altro nominativo: nessuna risposta")
# comandi V3
check(cmd(fm.SYSOP_LOCK_V2)["esito"] == 0 and n.lock_v2 and cmd(fm.SYSOP_UNLOCK)["esito"] == 0 and not n.lock_v2, "blocca e sblocca in v2")
check(cmd(fm.SYSOP_SET_ATTESA, 30)["esito"] == 0 and n.wait_min == 30 and cmd(fm.SYSOP_SET_ATTESA, 0)["esito"] == 1, "attesa a fine QSO 1-255 minuti")
check(cmd(fm.SYSOP_SET_FORZA_V3, 3)["esito"] == 0 and n.force == 3, "comando forzato da mobile e nodo")
check(cmd(fm.SYSOP_FREQ_V3, fm.sysop_freq_param(433700))["esito"] == 0 and n.freq_khz == 433700 and ("freq", 433700) in n.events, "frequenza V3 433,700 MHz")
check(cmd(fm.SYSOP_GRADINO_V3, 9)["esito"] == 0 and n.rung == 9 and cmd(fm.SYSOP_GRADINO_V3, 15)["esito"] == 1, "gradino di rendez-vous 0-14")
r = cmd(fm.SYSOP_STATO_ESTESO)
check(r["esito"] == 0 and (r["dati"] >> 16) & 255 == 9 and r["dati"] & 0xFFFF == 0xFFFF, "stato esteso: flag, gradino 9, orologio senza ora")
# testi da remoto
ctr[0] += 1
r = fm.verify_sysop_risp(key, n.handle(fm.enc_sysop_testo(key, "IU5HJU", 0, ctr[0], "Ripetitore di prova"), 600.0))
check(r and r["esito"] == 0 and n.ident == "Ripetitore di prova", "testo di identificazione da remoto (slot 0)")
ctr[0] += 1
r = fm.verify_sysop_risp(key, n.handle(fm.enc_sysop_testo(key, "IU5HJU", 3, ctr[0], "Arrivo tra 10 minuti"), 600.0))
check(r and r["esito"] == 0 and r["dati"] == 3 and n.texts[2] == "Arrivo tra 10 minuti", "testo predeterminato 3 da remoto")
check(fm.verify_sysop_risp(key, n.handle(fm.enc_sysop_testo(key, "IU5HJU", 3, 1, "x"), 600.0))["esito"] == fm.SYSOP_ESITO_CONTATORE, "testo con contatore basso: esito 4")
check(n.handle(fm.enc_sysop_testo(bytes(16), "IU5HJU", 3, 999, "x"), 600.0) is None, "testo con firma sbagliata: nessuna risposta")
print("tutte le prove passate" if not fails else "%d prove fallite" % fails)
sys.exit(1 if fails else 0)
