"""Prove dei frame mesh e dei campi nuovi: python3 -I tests/sim/test_frame_mesh.py"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import frame_mesh as fm  # noqa: E402
import sim_immagini as sim  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


# nominativo compatto
for c in ("IU5HJU", "IK5XYZ/P", "A1B", "IU5HJU-1"):
    check(fm.unpack_call(fm.pack_call(c)) == c, f"nominativo compatto {c}")
check(len(fm.pack_call("IU5HJU")) == 6, "nominativo compatto: 6 byte per 8 caratteri")
try:
    fm.pack_call("IU5HJU123")
    check(False, "nominativo di 9 caratteri deve dare errore")
except ValueError:
    check(True, "nominativo di 9 caratteri: errore")

# posizione
p = fm.unpack_pos(fm.pack_pos({"loc": "JN53ab"}))
check(p == {"loc": "JN53ab"} and len(fm.pack_pos({"loc": "JN53ab"})) == 7, "posizione come locatore: 7 byte")
g = fm.unpack_pos(fm.pack_pos({"lat": 43.7712, "lon": 11.2486}))
check(abs(g["lat"] - 43.7712) < 2e-5 and abs(g["lon"] - 11.2486) < 3e-5 and len(fm.pack_pos({"lat": 1.0, "lon": 2.0})) == 7, f"posizione GPS: errore {abs(g['lat'] - 43.7712) * 111000:.1f} m in latitudine")
gs = fm.unpack_pos(fm.pack_pos({"lat": -33.9, "lon": -151.2}))
check(abs(gs["lat"] + 33.9) < 2e-5 and abs(gs["lon"] + 151.2) < 3e-5, "posizione GPS con segni negativi")

# identificativo globale e salti
check(fm.object_id("IU5HJU", 1) == fm.object_id("iu5hju", 1) and fm.object_id("IU5HJU", 1) != fm.object_id("IU5HJU", 2) and fm.object_id("IU5HJU", 1) != fm.object_id("IK5XYZ", 1), "identificativo globale: stesso (nominativo, contatore) = stesso id")
fl = fm.data_flags(1 | 4, relayed=True, hops=2)
sp = fm.split_data_flags(fl)
check(sp == {"base": 5, "relayed": True, "hops": 2}, f"flag DATA con ripetuto e salti: {sp}")

# beacon
b = fm.enc_beacon("IU5HJU")
d = fm.decode(b)
check(len(b) == 7 and d["nome"] == "BEACON" and d["call"] == "IU5HJU", "BEACON: 7 byte, solo nominativo")
# BEACON con l'ora e l'annuncio della finestra dati (05/12/2026, Road9 della roadmap del nodo)
bt16 = fm.enc_beacon("IU5HJU", 1_800_000_000_123, 25, 1)
bt18 = fm.enc_beacon("IU5HJU", 1_800_000_000_123, 25, 1, 20, 10)
d16, d18 = fm.decode(bt16), fm.decode(bt18)
check(len(bt16) == 16 and len(bt18) == 18 and bt18[:16] == bt16 and "win_in" not in d16, "BEACON con l'ora: 16 byte; con l'annuncio della finestra 18 (i primi 16 sono quelli di prima)")
check(d18["win_in"] == 20 and d18["win_len"] == 10 and d18["utc_ms"] == 1_800_000_000_123 and d18["hops"] == 1, "BEACON da 18 byte: secondi alla finestra e durata, ora intatta")
check(fm.decode(fm.enc_beacon("IU5HJU", 1_800_000_000_000, 5, 0, 255, 255))["win_in"] == 255, "255 = dati sempre aperti")
check(fm.decode(bt18[:17]) is None and fm.decode(bt18 + b"\x00") is None and fm.decode(bt16[:15]) is None, "17 e 19 byte si scartano")
for bad in ({"win_in": 5}, {"win_len": 5}, {"win_in": 256, "win_len": 5}, {"win_in": 5, "win_len": -1}):
    try:
        fm.enc_beacon("IU5HJU", 1_800_000_000_000, 5, 0, **bad)
        check(False, "annuncio incompleto o fuori campo rifiutato")
    except ValueError:
        check(True, "annuncio incompleto o fuori campo rifiutato")
try:
    fm.enc_beacon("IU5HJU", None, None, 0, 5, 10)
    check(False, "l'annuncio senza l'ora e' rifiutato")
except (ValueError, TypeError):
    check(True, "l'annuncio senza l'ora e' rifiutato")

# frame mesh
d = fm.decode(fm.enc_poll("IU5HJU", "IK5XYZ"))
check(d["nome"] == "POLL" and d["caller"] == "IU5HJU" and d["target"] == "IK5XYZ", "POLL")
d = fm.decode(fm.enc_poll_reply("IK5XYZ", {"loc": "JN54xx"}, -118, -7, 0x7FFF, 3, 100))
check(d["nome"] == "POLL_REPLY" and d["pos"] == {"loc": "JN54xx"} and d["rssi"] == -118 and d["snr"] == -7 and d["rung_mask"] == 0x7FFF and d["codes"] == 3, "POLL-REPLY: posizione, rapporto, capacita'")
oid = fm.object_id("IU5HJU", 7)
d = fm.decode(fm.enc_req_relay(oid, "IU5HJU", "IZ5AAA", 20000))
check(d["nome"] == "REQ_RELAY" and d["obj"] == oid and d["dest"] == "IZ5AAA" and d["size"] == 20000 and len(fm.enc_req_relay(oid, "IU5HJU", "IZ5AAA", 1)) == 21, "RICHIESTA-RIPETITORI con identificativo a 32 bit (21 byte)")
d = fm.decode(fm.enc_offer_relay(oid, "IK5XYZ", {"lat": 43.7, "lon": 11.2}, 4, 5, 9, -3, fm.CODE_SELECTIVE | fm.CODE_FOUNTAIN, 120))
check(d["obj"] == fm.short_id(oid) and d["nome"] == "OFFER_RELAY" and d["rung_src"] == 4 and d["rung_dst"] == 5 and d["margin_src"] == 9 and d["margin_dst"] == -3 and d["codes"] == 3 and abs(d["pos"]["lat"] - 43.7) < 1e-4,
      "OFFERTA: posizione, gradini (un byte) verso mittente e destinatario, margini, codici")
mem = [("IK5XYZ", fm.ADMIT, 0), ("IZ5AAA", fm.ADMIT, 1), ("IW5BBB", fm.RESERVE, 2), ("IU5CCC", fm.EXCLUDE, 3)]
d = fm.decode(fm.enc_group(oid, fm.CODE_FOUNTAIN, 6, 128, 16, 0xBEEF, 1795000000, mem))
check(d["nome"] == "GROUP" and d["members"] == mem and d["k"] == 128 and d["rung"] == 6 and d["start"] == 1795000000 and d["seed"] == 0xBEEF, "GRUPPO: membri con stato e turno, codice, parametri, ora di inizio")
d = fm.decode(fm.enc_group(oid, fm.CODE_SELECTIVE, 6, 128, 16, 0, 1795000000, mem, fm.MODE_PINGPONG, 250, 3))
check(d["mode"] == fm.MODE_PINGPONG and d["guard_ms"] == 250 and d["rev"] == 3 and d["members"] == mem, "GRUPPO: modalita' ping-pong, guardia 250 ms, revisione 3")
check(len(fm.enc_group(oid, fm.CODE_SELECTIVE, 6, 128, 16, 0, 1795000000, mem[:2])) == 33, "GRUPPO a due membri: 33 byte (19 + 7 per membro)")
check(fm.decode(fm.enc_group(oid, 1, 6, 128, 16, 0, 1, mem, guard_ms=255))["guard_ms"] == 260, "guardia arrotondata per eccesso a multipli di 10 ms")
try:
    fm.enc_group(oid, 1, 6, 128, 16, 0, 1, mem, rev=256)
    check(False, "revisione oltre 255 rifiutata")
except ValueError:
    check(True, "revisione oltre 255 rifiutata")
check(fm.group_admit(mem) == ["IK5XYZ", "IZ5AAA"], "membri ammessi nell'ordine dei turni (riserva e esclusi fuori)")
check([fm.piece_owner(p, 2) for p in range(6)] == [0, 1, 0, 1, 0, 1] and [fm.piece_owner(p, 4) for p in range(8)] == [0, 1, 2, 3, 0, 1, 2, 3], "assegnazione dei pezzi: alternano i gruppi pari/dispari e ruotano nel gruppo")
check(fm.piece_owner(0, 1) == 0 and fm.piece_owner(5, 1) == 0, "un solo ammesso: tutti i pezzi a lui")
check(fm.scegli_modalita(3, False) == fm.MODE_PINGPONG and fm.scegli_modalita(2, False) == fm.MODE_TWO_PHASE and fm.scegli_modalita(4, True) == fm.MODE_TWO_PHASE, "regola: ping-pong con almeno 3 ripetitori che non si coprono, altrimenti due fasi")
# ---- HAVE (14/10): un ripetitore dice al mittente cosa ha
hv = fm.enc_have(oid, 2, 5, 0xF0F0F0F0F0F0F0F0, -118, -7, 12)
d = fm.decode(hv)
check(len(hv) == 18 and d["nome"] == "HAVE" and d["obj"] == fm.short_id(oid) and d["rev"] == 2 and d["base"] == 5 and d["bitmap"] == 0xF0F0F0F0F0F0F0F0 and d["rssi"] == -118 and d["snr"] == -7 and d["loss_pct"] == 12, "HAVE: 18 byte, identificativo, revisione, base, mappa a 64 blocchi, RSSI, SNR, perdita")
check(fm.decode(hv[:-1]) is None and fm.decode(hv + b"\0") is None, "HAVE troncata o con byte in piu': scartata")
check(fm.SUB["HAVE"] == 10 and 1 <= fm.SUB["HAVE"] <= 63, "HAVE e' un sottotipo mesh (1-63)")
owner = lambda b: b % 3 == 1                                   # i blocchi di competenza di questo ripetitore: 1, 4, 7, ...
held = {1, 4, 7, 10, 12, 13}                                   # ha i primi quattro suoi, poi il 12 e il 13 (di altri)
base, bm = fm.have_pack(held, owner, 20)
check(base == 16, "base = primo blocco suo che manca (16: ha 1, 4, 7, 10, 13 e gli manca il 16) (%d)" % base)
base, bm = fm.have_pack({1, 4, 7, 10, 13}, owner, 14)
check(base == 14 and bm == 0, "tutti i suoi blocchi tenuti: base = numero dei blocchi (nulla manca)")
base, bm = fm.have_pack({1, 4, 6, 7}, owner, 20)
check(base == 10, "base = 10 (il primo suo blocco mancante)")
back = fm.have_unpack(base, bm, 20, owner)
check(back == {1, 4, 7}, "il mittente ricostruisce i blocchi tenuti usando la competenza: tutti i suoi prima della base (%s)" % sorted(back))
check(fm.have_unpack(base, bm, 20) == set(), "senza conoscere la competenza i blocchi prima della base sono ignoti")
base, bm = fm.have_pack({4, 5, 6}, lambda b: True, 100)
check(base == 0 and fm.have_unpack(base, bm, 100) == {4, 5, 6}, "il blocco 0 manca: base 0 e la mappa porta i blocchi tenuti 4, 5, 6")
base, bm = fm.have_pack(set(range(0, 70)) - {3}, lambda b: True, 100)
check(base == 3 and fm.have_unpack(base, bm, 100, lambda b: True) == (set(range(0, 67)) - {3}), "la mappa copre 64 blocchi da base: oltre base+63 i blocchi tenuti sono ignoti")
d = fm.decode(fm.enc_group_ack(oid, rung=6))
check(d["nome"] == "GROUP_ACK" and not d["veto"], "CONFERMA")
d = fm.decode(fm.enc_group_ack(oid, "IW5BBB", 6))
check(d["veto"] and d["veto_call"] == "IW5BBB", "VETO con il membro che non si sente")
check(fm.decode(b"\x3e\x63" + bytes(10)) is None and fm.decode(b"\x2e\x01" + bytes(12)) is None and fm.decode(fm.enc_group(oid, 1, 1, 1, 1, 1, 1, mem)[:-3]) is None,
      "frame sconosciuti o troncati: scartati")

d = fm.decode(fm.enc_vote("IU5HJU", 0xBEEF, 14, 3))
check(len(fm.enc_vote("IU5HJU", 1, 0, 1)) == 12 and d["nome"] == "VOTE" and d["call"] == "IU5HJU" and d["session"] == 0xBEEF and d["margin"] == 14 and d["node"] == 3, "VOTO: 12 byte, nominativo, sessione, margine, nodo")
check(fm.vote_winner([(10, 2), (14, 5)]) == 5 and fm.vote_winner([(12, 4), (12, 2)]) == 2, "vince il margine piu' alto; a parita' l'identificativo piu' basso")
# i frame V3 gia' esistenti con i campi nuovi
h = sim.decode(sim.enc_hello(1, "IU5HJU", "SX1278", 0x7FFF, 255, 100, reply=True, rssi=-110, snr=-4, pos={"loc": "JN53ab"}))
check(h["call"] == "IU5HJU" and h["rssi"] == -110 and h["pos"] == {"loc": "JN53ab"} and h["len"] == sim.decode(sim.enc_hello(1, "IU5HJU", "SX1278", 0x7FFF, 255, 100, reply=True, rssi=-110, snr=-4))["len"] + 7,
      "HELLO con rapporto e posizione: 7 byte in piu'")
h = sim.decode(sim.enc_hello(1, "IU5HJU", "SX1278", 0x7FFF, 255, 100, pos={"lat": 43.7, "lon": 11.2}))
check("pos" in h and "rssi" not in h, "HELLO con la sola posizione (primo contatto, senza rapporto)")
o = sim.decode(sim.enc_offer(2, "IU5HJU", 0, 20000, 16, 1250, 0, 0, [400, 1250], 0xDEADBEEF, pos={"loc": "JN53ab"}))
check(o["crc"] == 0xDEADBEEF and o["pos"] == {"loc": "JN53ab"} and o["layer_ends"] == [400, 1250], "OFFER con la posizione del mittente")
o = sim.decode(sim.enc_offer(2, "IU5HJU", 0, 20000, 16, 1250, 0, 0, [400, 1250], 0xDEADBEEF))
check("pos" not in o and o["crc"] == 0xDEADBEEF, "OFFER senza posizione ancora decodificabile (compatibilita' del simulatore)")
dt = sim.decode(sim.enc_data(3, 10, b"x" * 16, fm.data_flags(1, relayed=True, hops=2)))
check(dt["relayed"] and dt["hops"] == 2 and dt["flags"] & 1 and dt["offset"] == 10, "DATA con ripetuto e numero di salti")
dt = sim.decode(sim.enc_data(3, 10, b"x" * 16, 1))
check(not dt["relayed"] and dt["hops"] == 0, "DATA normale: non ripetuto, 0 salti")

d = fm.decode(fm.enc_node_info("IK5XYZ", 3, 144900, 3))
check(len(fm.enc_node_info("IK5XYZ", 3, 144900, 3)) == 14 and d["nome"] == "NODE_INFO" and d["call"] == "IK5XYZ" and d["node"] == 3 and d["service_khz"] == 144900 and d["caps"] == 3, "NODO: 14 byte, nominativo, identificativo, canale di servizio e capacita'")
key = bytes(range(16))
sy = fm.enc_sysop(key, "IU5HJU", fm.SYSOP_SET_ATTESA, 30, 5)
d = fm.verify_sysop(key, sy, 4)
check(len(sy) == 23 and d is not None and d["cmd"] == fm.SYSOP_SET_ATTESA and d["arg"] == 30 and d["call"] == "IU5HJU", "SYSOP: comando firmato, 23 byte, firma e contatore verificati")
check(fm.verify_sysop(key, sy, 5) is None and fm.verify_sysop(bytes(16), sy, 4) is None and fm.verify_sysop(key, sy[:-1] + bytes([sy[-1] ^ 1]), 4) is None, "SYSOP: contatore gia' usato, chiave sbagliata o firma alterata: rifiutato")
# SYSOP V3 con i codici della V2 (02/12/2026): stesso frame, gli stessi sette codici e parametri, esiti uguali, risposta firmata, testi da remoto
check([fm.SYSOP_STATO, fm.SYSOP_SPEGNI, fm.SYSOP_RIACCENDI, fm.SYSOP_SPEGNI_A_TEMPO, fm.SYSOP_RIAVVIA, fm.SYSOP_IDENTIFICA, fm.SYSOP_POTENZA] == [1, 2, 3, 4, 5, 6, 7], "SYSOP: i codici 1-7 sono quelli della V2")
check(fm.sysop_param_ok(fm.SYSOP_POTENZA, 17) and not fm.sysop_param_ok(fm.SYSOP_POTENZA, 18) and fm.sysop_param_ok(fm.SYSOP_SPEGNI_A_TEMPO, 1440) and not fm.sysop_param_ok(fm.SYSOP_SPEGNI_A_TEMPO, 0) and not fm.sysop_param_ok(99, 0), "SYSOP: limiti dei parametri come nella V2 (potenza 2-17 dBm, spegnimento 1-1440 minuti)")
pw = fm.verify_sysop(key, fm.enc_sysop(key, "IU5HJU", fm.SYSOP_POTENZA, 10, 6), 5)
check(pw is not None and pw["cmd"] == 7 and pw["arg"] == 10, "SYSOP: POTENZA 10 dBm nel frame V3, stessa firma e contatore")
rs = fm.enc_sysop_risp(key, "IZ5NODO", fm.SYSOP_STATO, fm.SYSOP_ESITO_OK, 6, 0x00110001)
dr = fm.verify_sysop_risp(key, rs)
check(len(rs) == 26 and dr is not None and dr["cmd"] == 1 and dr["esito"] == 0 and dr["counter"] == 6 and dr["dati"] == 0x00110001, "SYSOP_RISP: risposta firmata con codice, esito, contatore e dati")
check(fm.verify_sysop_risp(bytes(16), rs) is None and fm.verify_sysop_risp(key, rs[:-1] + bytes([rs[-1] ^ 1])) is None, "SYSOP_RISP: chiave sbagliata o firma alterata: rifiutata")
st = fm.enc_sysop_testo(key, "IU5HJU", 1, 7, "Arrivo tra 10 minuti")
dt2 = fm.verify_sysop_testo(key, st, 6)
check(dt2 is not None and dt2["slot"] == 1 and dt2["text"] == "Arrivo tra 10 minuti" and dt2["counter"] == 7, "SYSOP_TESTO: testo da remoto firmato")
check(fm.verify_sysop_testo(key, st, 7) is None and fm.verify_sysop_testo(bytes(16), st, 6) is None, "SYSOP_TESTO: contatore gia' usato o chiave sbagliata")
check(fm.sysop_freq_param(433700) == 1348 and fm.sysop_param_ok(fm.SYSOP_FREQ_V3, 1348), "SYSOP_FREQ_V3: 433,700 MHz = parametro 1348")
fi = fm.decode(fm.enc_forza_img("IK5XYZ", fm.FORZA_DA_NODO, 7))
check(len(fm.enc_forza_img("IK5XYZ", 0, 1)) == 11 and fi["nome"] == "FORZA_IMG" and fi["call"] == "IK5XYZ" and fi["origine"] == fm.FORZA_DA_NODO and fi["richiesta"] == 7, "FORZA_IMG: 11 byte, da una mobile V3 o da un altro nodo")
an = fm.decode(fm.enc_refl_annuncio([("IK5XYZ", 30), ("IZ5AAA", 400)]))
check(an["nome"] == "REFL_ANNUNCIO" and an["entries"] == [("IK5XYZ", 30), ("IZ5AAA", 400)] and len(fm.enc_refl_annuncio([("IK5XYZ", 1)])) == 11, "REFL_ANNUNCIO: stazioni sentite dal gateway, 8 byte a voce")
inner = fm.enc_poll("IU5HJU", "IK5XYZ")
ino = fm.decode(fm.enc_refl_inoltro("IK5XYZ", "IU5HJU", 3, inner))
check(ino["nome"] == "REFL_INOLTRO" and ino["dest"] == "IK5XYZ" and ino["src"] == "IU5HJU" and ino["ttl"] == 3 and ino["inner"] == inner and fm.decode(ino["inner"])["nome"] == "POLL", "REFL_INOLTRO: busta con il frame V3 dentro")
es = fm.decode(fm.enc_refl_esito("IK5XYZ", fm.ESITO_NON_TROVATO))
check(es["nome"] == "REFL_ESITO" and es["code"] == fm.ESITO_NON_TROVATO and len(fm.enc_refl_esito("IK5XYZ", 0)) == 9, "REFL_ESITO: 9 byte")
# ---- revisione 0.2: opzioni, profili fisici, cambio di banda ----
check(fm.short_id(fm.object_id("IU5HJU", 7)) == fm.object_id("IU5HJU", 7) & 0xFFFF and fm.object_id("IU5HJU", 7) > 0xFFFF, "identificativo a 32 bit; la forma corta (sessione) e' la parte bassa")
opts = [fm.opt_revision(), fm.opt_profiles([(fm.PROFILE_SUBGHZ, 0x7FFF), (fm.PROFILE_2G4, 0x00FF)])]
h = sim.decode(sim.enc_hello(1, "IU5HJU", "SX1278", 0x7FFF, 255, 100, pos={"loc": "JN53ab"}, opts=opts))
check(h["flags"] & fm.F_OPT and h["opts"][fm.OPT_REV] == bytes([fm.REVISION]) and fm.parse_profiles(h["opts"][fm.OPT_PROFILES]) == [(0, 0x7FFF), (1, 0x00FF)] and h["pos"] == {"loc": "JN53ab"},
      "HELLO con posizione e opzioni: revisione e due profili fisici (430 MHz e 2,4 GHz)")
base = len(sim.enc_hello(1, "IU5HJU", "SX1278", 0x7FFF, 255, 100))
check(len(sim.enc_hello(1, "IU5HJU", "SX1278", 0x7FFF, 255, 100, opts=opts)) == base + 3 + 8, f"le opzioni costano solo quando ci sono: HELLO base {base} byte, +11 byte con revisione e due profili")
future = sim.enc_hello(1, "IU5HJU", "SX1278", 0x7FFF, 255, 100, opts=[(77, b"xyz"), fm.opt_revision()])
hf = sim.decode(future)
check(hf["opts"][77] == b"xyz" and hf["opts"][fm.OPT_REV] == bytes([fm.REVISION]) and hf["call"] == "IU5HJU", "un'opzione di tipo sconosciuto non rompe la lettura delle altre (compatibilita' in avanti)")
check(sim.decode(sim.enc_hello(1, "IU5HJU", "SX1278", 0x7FFF, 255, 100) + b"") ["flags"] & fm.F_OPT == 0, "un HELLO della revisione 0.1 (senza opzioni) si legge ancora")
try:
    fm.unpack_opts(b"\x01\x05ab")
    check(False, "opzioni troncate: errore")
except ValueError:
    check(True, "opzioni troncate: errore")
o = sim.decode(sim.enc_offer(2, "IU5HJU", 0, 20000, 16, 1250, 0, 0, [400, 1250], 0xDEADBEEF, pos={"loc": "JN53ab"}, opts=[fm.opt_id32(fm.object_id("IU5HJU", 9))]))
check(o["crc"] == 0xDEADBEEF and o["pos"] == {"loc": "JN53ab"} and int.from_bytes(o["opts"][fm.OPT_ID32], "big") == fm.object_id("IU5HJU", 9), "OFFER con posizione e identificativo a 32 bit in opzione")
b = fm.enc_band_set(0xABCD, fm.PROFILE_2G4, 3, 2, 15, 3, fm.BAND_AT_UTC, 1795000000)
d = fm.decode(b)
check(len(b) == 14 and d["nome"] == "BAND_SET" and d["profile"] == 1 and d["channel"] == 3 and d["rung"] == 2 and d["k"] == 15 and d["repeat"] == 3 and d["mode"] == fm.BAND_AT_UTC and d["start"] == 1795000000, "BAND-SET: 14 byte, profilo, canale, gradino, k, quando")
d = fm.decode(fm.enc_band_ack(0xABCD, 1, 3))
check(d["nome"] == "BAND_ACK" and d["profile"] == 1 and d["channel"] == 3 and len(fm.enc_band_ack(1, 1, 3)) == 6, "BAND-ACK: 6 byte")
d = fm.decode(fm.enc_band_back(0xABCD, fm.BACK_PROBE_FAILED))
check(d["nome"] == "BAND_BACK" and d["reason"] == 1 and len(fm.enc_band_back(1, 1)) == 5, "BAND-BACK: ritorno alla banda base, 5 byte")
d = fm.decode(fm.enc_offer_relay(fm.object_id("IU5HJU", 1), "IK5XYZ", {"loc": "JN53ab"}, 13, fm.NOT_HEARD, 9, -3, 3, 100))
check(d["rung_src"] == 13 and d["rung_dst"] == fm.NOT_HEARD, "OFFERTA: il gradino non sentito (255) non confonde piu' R15 o altri gradini futuri")
check(all(v < 64 for k, v in fm.SUB.items() if not k.startswith(("BAND_", "SYSOP", "REFL_"))) and all(64 <= v < 128 for k, v in fm.SUB.items() if k.startswith(("BAND_", "SYSOP", "REFL_"))), "sottotipi: 1-63 mesh, 64-127 collegamento e banda, 128-255 riservati")
b = fm.enc_band_set_freq(0xABCD, fm.PROFILE_SUBGHZ, 433955, 12, 3, 3, fm.BAND_AT_UTC, 1795000000)
d = fm.decode(b)
check(len(b) == 17 and d["nome"] == "BAND_SET_FREQ" and d["freq_khz"] == 433955 and d["rung"] == 12 and d["start"] == 1795000000, "BAND-SET con frequenza esplicita: 17 byte (le frequenze sono configurabili, le tabelle possono differire)")
d = fm.decode(fm.enc_band_ack_freq(0xABCD, fm.PROFILE_2G4_UART, 2424000, -97))
check(d["nome"] == "BAND_ACK_FREQ" and d["freq_khz"] == 2424000 and d["rssi_dbm"] == -97 and len(fm.enc_band_ack_freq(1, 1, 1)) == 10 and fm.decode(fm.enc_band_ack_freq(1, 1, 1))["rssi_dbm"] == fm.RSSI_UNKNOWN, "BAND-ACK con frequenza esplicita e RSSI del canale misurato dal ricevitore: 10 byte (controproposta)")
check(all(64 <= fm.SUB[k] < 128 for k in ("BAND_SET_FREQ", "BAND_ACK_FREQ")), "i sottotipi nuovi stanno nell'intervallo 64-127")
# compatibilita' con la v2: nessun frame V3 e' un pacchetto v2 e viceversa (la v2 scarta la versione diversa da 2)
v2 = bytes([0x21]) + bytes(8)                       # byte 0: versione 2, modo 1 (Codec2 1200)
check(fm.decode(v2) is None and sim.decode(v2) is None, "un pacchetto v2 non viene decodificato dai decoder V3")
v3 = [fm.enc_beacon("IU5HJU"), fm.enc_poll("IU5HJU", "IK5XYZ"), fm.enc_vote("IU5HJU", 1, 3, 1), sim.enc_hello(1, "IU5HJU", "SX1278", 0x7FFF, 255, 100), sim.enc_data(1, 0, b"x" * 16)]
check(all((f[0] >> 4) == 3 for f in v3), "tutti i frame V3 hanno la versione 3 nel nibble alto: una stazione v2 li scarta")
print("frame mesh: tutte le prove passate" if not fails else f"{fails} prove fallite")
sys.exit(1 if fails else 0)
