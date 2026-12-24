"""Formati dei frame del mesh V3 e dei campi nuovi (posizione, identificativo globale, salti). Studio: provato solo con tests/sim/test_frame_mesh.py,
non con le schede. Tutti i numeri sono big endian. Il byte 0 e' 0x30 | tipo (come in docs/protocollo-immagini.md).

Tipi nuovi:  13 = BEACON (7 byte, solo nominativo)   14 = MESH (sottotipo nel byte 1)

POSIZIONE (7 byte, regola fissa del progetto: locatore o GPS assoluta):
  byte 0 = 0 -> locatore: 6 caratteri ASCII (per esempio JN53ab)
  byte 0 = 1 -> GPS: latitudine (3 byte) e longitudine (3 byte), (lat+90)/180 e (lon+180)/360 su 24 bit: risoluzione circa 1,2 m e 2,4 m
NOMINATIVO COMPATTO (6 byte = 8 caratteri da 6 bit): 0 riempimento, 1-10 cifre, 11-36 lettere, 37 '/', 38 '-'.
"""
import hmac
import hashlib
import struct
import zlib

VERSION = 3
REVISION = 2                                   # revisione 0.2 dei frame (23/11/2026): opzioni TLV, profili, banda, id a 32 bit
T_BEACON, T_MESH = 13, 14
# Sottotipi del frame 14: 1-63 mesh, 64-127 collegamento e cambio di banda, 128-255 riservati (spazio per le funzioni future)
SUB = dict(OBJ_PHONE=17, MSG_ACK=16, MSG=15, VOCE_SESS=14, VOCE=13, TESTO=12, POLL=1, POLL_REPLY=2, REQ_RELAY=3, OFFER_RELAY=4, GROUP=5, GROUP_ACK=6, VOTE=7, NODE_INFO=8, FORZA_IMG=9, HAVE=10, GRAFO=11, BAND_SET=64, BAND_ACK=65, BAND_BACK=66, BAND_SET_FREQ=67, BAND_ACK_FREQ=68, SYSOP=70, SYSOP_RISP=71, SYSOP_TESTO=72, REFL_ANNUNCIO=80, REFL_INOLTRO=81, REFL_ESITO=82)
SUBNAME = {v: k for k, v in SUB.items()}
ADMIT, EXCLUDE, RESERVE = 0, 1, 2            # stato di un membro nel GRUPPO (RISERVA = ascolta e tiene i pezzi, non trasmette finche' non entra)
MODE_TWO_PHASE, MODE_PINGPONG = 0, 1          # modalita' del GRUPPO (30/11/2026): due fasi, oppure ping-pong (S e un ripetitore parlano insieme, RX e TX si scambiano a ogni slot)
CODE_SELECTIVE, CODE_FOUNTAIN = 1, 2          # maschera dei codici supportati
PROFILE_SUBGHZ, PROFILE_2G4, PROFILE_2G4_UART = 0, 1, 2   # profilo fisico: 0 = 430-440 MHz (R0-R14, SX1278/SX1262), 1 = 2,4 GHz con radio SPI (SX1280/SX1281; scala da definire), 2 = 2,4 GHz con modulo UART trasparente (tubo opaco, es. Ebyte E28-2G4T27SX)
BAND_AT_ACK, BAND_AT_UTC = 0, 1               # BAND-SET: il cambio avviene alla fine del BAND-ACK oppure all'ora UTC indicata
BACK_PROBE_FAILED, BACK_TIMEOUT, BACK_USER = 1, 2, 3
F_OPT = 128                                   # flag dei frame di controllo: in coda ci sono opzioni TLV
OPT_REV, OPT_PROFILES, OPT_SIGN, OPT_ID32, OPT_DEST, OPT_SLOTS, OPT_GROUP, OPT_ROLE, OPT_PP, OPT_FINAL, OPT_ROUTE = 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11    # tipi di opzione (OPT_SIGN: riservata alla firma di autenticita', formato da definire)
F_RELAYED, HOP_SHIFT = 16, 5                  # flag del frame DATA: bit 4 = ritrasmesso da un ripetitore, bit 5-7 = numero di salti (0-7)

_CH = "\0" + "0123456789" + "ABCDEFGHIJKLMNOPQRSTUVWXYZ" + "/-"


# ---------------------------------------------------------------------------------------------------------------- nominativo compatto
def pack_call(call):
    call = call.upper()
    if not 1 <= len(call) <= 8 or any(c not in _CH[1:] for c in call):
        raise ValueError(f"nominativo non codificabile: {call!r}")
    v = 0
    for i in range(8):
        v = (v << 6) | (_CH.index(call[i]) if i < len(call) else 0)
    return v.to_bytes(6, "big")


def unpack_call(b):
    v = int.from_bytes(b[:6], "big")
    out = []
    for i in range(8):
        k = (v >> (6 * (7 - i))) & 63
        if k == 0:
            break
        if k >= len(_CH):
            raise ValueError("carattere non valido")
        out.append(_CH[k])
    return "".join(out)


# --------------------------------------------------------------------------------------------------------------------- posizione
def pack_pos(pos):
    """pos = {'loc': 'JN53ab'} oppure {'lat': ..., 'lon': ...}. 7 byte."""
    if pos.get("lat") is not None:
        la = round((pos["lat"] + 90.0) / 180.0 * (1 << 24))
        lo = round((pos["lon"] + 180.0) / 360.0 * (1 << 24))
        la, lo = min(max(la, 0), (1 << 24) - 1), min(max(lo, 0), (1 << 24) - 1)
        return b"\x01" + la.to_bytes(3, "big") + lo.to_bytes(3, "big")
    loc = pos["loc"]
    if len(loc) != 6 or not loc.isascii():
        raise ValueError("il locatore deve avere 6 caratteri (per esempio JN53ab)")
    return b"\x00" + loc.encode("ascii")


def unpack_pos(b):
    if b[0] == 1:
        return {"lat": int.from_bytes(b[1:4], "big") / (1 << 24) * 180.0 - 90.0, "lon": int.from_bytes(b[4:7], "big") / (1 << 24) * 360.0 - 180.0}
    if b[0] == 0:
        return {"loc": b[1:7].decode("ascii")}
    raise ValueError("tipo di posizione sconosciuto")


# ------------------------------------------------------------------------------------------------------------ identificativo globale
def crc16(data, crc=0xFFFF):
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def object_id(origin_call, counter):
    """Identificativo globale dell'oggetto a 32 bit: CRC32 di (nominativo di origine + contatore a 16 bit). Lo stesso su tutti i ripetitori e per il destinatario.
    Nel DATA e nei frame brevi si usa la forma corta a 16 bit (short_id); l'identificativo intero sta in OFFER e RICHIESTA-RIPETITORI."""
    return zlib.crc32(origin_call.upper().encode("ascii") + struct.pack(">H", counter & 0xFFFF))


def short_id(obj32):
    """Parte bassa a 16 bit dell'identificativo: e' la sessione dei frame DATA."""
    return obj32 & 0xFFFF


# ----------------------------------------------------------------------------------------------------------------------------- opzioni TLV
def pack_opts(opts):
    """opts = [(tipo, bytes), ...] -> byte 'tipo, lunghezza, valore' uno dopo l'altro, fino alla fine del frame."""
    out = b""
    for t, v in opts:
        if not 0 < t < 256 or len(v) > 255:
            raise ValueError("opzione non valida")
        out += bytes([t, len(v)]) + v
    return out


def unpack_opts(b):
    """Legge le opzioni fino alla fine; un tipo sconosciuto si salta (e' il modo di non rompere le versioni future). ValueError se troncate."""
    d, i = {}, 0
    while i < len(b):
        if i + 2 > len(b) or i + 2 + b[i + 1] > len(b):
            raise ValueError("opzioni troncate")
        d[b[i]] = b[i + 2:i + 2 + b[i + 1]]
        i += 2 + b[i + 1]
    return d


def opt_revision(rev=REVISION):
    return (OPT_REV, bytes([rev]))


def opt_profiles(profiles):
    """profiles = [(id_profilo, maschera_gradini_16bit), ...]: i profili fisici supportati e, per ognuno, i gradini."""
    return (OPT_PROFILES, b"".join(struct.pack(">BH", p, m) for p, m in profiles))


def parse_profiles(v):
    return [struct.unpack(">BH", v[i:i + 3]) for i in range(0, len(v) - len(v) % 3, 3)]


def opt_dest(call):
    """Destinatario dell'oggetto (30/11/2026): nominativo ASCII maiuscolo, al massimo 12 caratteri; "CQ" = tutti. Senza questa opzione vale come prima (risponde chiunque)."""
    c = call.strip().upper().encode("ascii")
    if not 1 <= len(c) <= 12:
        raise ValueError("destinatario da 1 a 12 caratteri")
    return (OPT_DEST, c)


def opt_final(call):
    """Destinatario FINALE dell'oggetto (06/12/2026, invio via nodo), solo nell'OFFER: quando l'opzione 5 e' il nodo a cui si manda (per esempio IU5HJU/N), questa dice a chi il nodo deve portare l'oggetto
    ("CQ" = a chi e' in ascolto, una sola volta; un nominativo = consegna con le regole del nodo). Stesso formato dell'opzione 5."""
    c = call.strip().upper().encode("ascii")
    if not 1 <= len(c) <= 12:
        raise ValueError("destinatario finale da 1 a 12 caratteri")
    return (OPT_FINAL, c)


def opt_route(radio_only=True):
    """Instradamento di un invio via nodo (06/12/2026), solo nell'OFFER: 1 = SOLO RADIO (il nodo non usa Internet), 0 = radio e rete. L'opzione si manda solo quando e' 1; senza l'opzione il nodo puo' usare
    anche Internet (NET attivo, il comportamento di partenza dell'app)."""
    return (OPT_ROUTE, bytes([1 if radio_only else 0]))


def opt_slots(n_slots, rnd):
    """CQ di gruppo (30/11/2026), nell'HELLO del mittente: quanti slot di risposta (da 1 a 8) e il numero del giro (0-255): ogni ricevitore risponde nello slot fmix32(CRC32(nominativo) ^ giro * 0x9E3779B1) % n."""
    if not 1 <= n_slots <= 8 or not 0 <= rnd <= 255:
        raise ValueError("slot da 1 a 8, giro da 0 a 255")
    return (OPT_SLOTS, bytes([n_slots, rnd]))


def opt_group(calls):
    """CQ di gruppo, nell'OFFER: i nominativi dei partecipanti, in ordine; la posizione nell'elenco e' lo slot di risposta di ognuno. Al massimo 8."""
    if not 1 <= len(calls) <= 8:
        raise ValueError("da 1 a 8 partecipanti")
    out = b""
    for c in calls:
        b = c.strip().upper().encode("ascii")
        if not 1 <= len(b) <= 12:
            raise ValueError("nominativo da 1 a 12 caratteri")
        out += bytes([len(b)]) + b
    return (OPT_GROUP, out)


def opt_role(roles):
    """Ruolo di ogni partecipante dell'elenco OPT_GROUP, nello stesso ordine (1 byte ciascuno): 0 = ricevitore, 1 = ripetitore verso il destinatario (decisione del 01/12/2026).
    Il ripetitore riceve come gli altri e in piu' apre una sessione propria con il destinatario dell'OFFER."""
    if not 1 <= len(roles) <= 8 or any(r not in (0, 1) for r in roles):
        raise ValueError("da 1 a 8 ruoli, 0 o 1")
    return (OPT_ROLE, bytes(roles))


def opt_pp(n_relays, guard_ms, rung):
    """Ping-pong, nell'OFFER che ogni ripetitore manda a D (decisione del 02/12/2026): numero di ripetitori (1-8), guardia in unita' di 10 ms (5 sigma dell'orologio peggiore) e gradino del
    ping-pong. D, che non sente S ne' il GRUPPO, sa cosi' quante HAVE aspettare prima dello STATUS e a che gradino passare."""
    if not 1 <= n_relays <= 8 or not 0 <= guard_ms <= 2550 or not 0 <= rung <= 14:
        raise ValueError("ripetitori 1-8, guardia 0-2550 ms, gradino 0-14")
    return (OPT_PP, bytes([n_relays, (guard_ms + 9) // 10, rung]))


def unpack_group(v):
    calls, i = [], 0
    while i < len(v):
        n = v[i]
        if n == 0 or i + 1 + n > len(v):
            raise ValueError("elenco dei partecipanti troncato")
        calls.append(v[i + 1:i + 1 + n].decode("ascii"))
        i += 1 + n
    return calls


def fmix32(x):
    """Rimescolamento a 32 bit di MurmurHash3 (non lineare): serve perche' il solo CRC32 e' lineare e due nominativi che cadono nello stesso slot ci ricadrebbero a ogni giro."""
    x &= 0xFFFFFFFF
    x ^= x >> 16
    x = (x * 0x85EBCA6B) & 0xFFFFFFFF
    x ^= x >> 13
    x = (x * 0xC2B2AE35) & 0xFFFFFFFF
    x ^= x >> 16
    return x


def slot_of(call, rnd, n):
    """Slot di risposta di un ricevitore nel giro `rnd` (prima di entrare nel gruppo): fmix32(CRC32 del nominativo maiuscolo ^ giro * 0x9E3779B1) modulo n."""
    import zlib
    return fmix32(zlib.crc32(call.strip().upper().encode("ascii")) ^ ((rnd * 0x9E3779B1) & 0xFFFFFFFF)) % n


def opt_id32(obj32):
    return (OPT_ID32, struct.pack(">I", obj32))


def data_flags(base, relayed=False, hops=0):
    return (base & 0x0F) | (F_RELAYED if relayed else 0) | ((min(hops, 7) & 7) << HOP_SHIFT)


def split_data_flags(flags):
    return {"base": flags & 0x0F, "relayed": bool(flags & F_RELAYED), "hops": flags >> HOP_SHIFT}


# ---------------------------------------------------------------------------------------------------------------------------- frame
WIN_ALWAYS_OPEN = 255          # BEACON da 18 byte: «dati sempre aperti» (nodo con la seconda radio)


def enc_beacon(call, utc_ms=None, sigma_ms=None, hops=0, win_in=None, win_len=None):
    """7 byte: intestazione + nominativo compatto (primo contatto: la regola ammette solo il nominativo). Con `utc_ms` (millisecondi Unix dell'inizio della trasmissione),
    `sigma_ms` (incertezza, 1-65535 ms) e `hops` (salti dalla sorgente dell'ora, 0-255) diventano 16 byte: l'ora viaggia nel BEACON (decisione del 02/12/2026, docs/messaggi-v3.md).
    Formato: secondi Unix (32 bit), millisecondi (16 bit, 0-999), incertezza (16 bit), salti (8 bit).
    Con `win_in` e `win_len` (solo insieme all'ora) diventano 18 byte: l'annuncio della FINESTRA DATI del nodo (05/12/2026, docs/roadmap-nodo-v3.md, Road9): secondi alla prossima finestra (0-254; 255 = dati sempre aperti)
    e durata della finestra in secondi (0-255)."""
    b = bytes([(VERSION << 4) | T_BEACON]) + pack_call(call)
    if utc_ms is None:
        if win_in is not None or win_len is not None:
            raise ValueError("l'annuncio della finestra viaggia solo con l'ora")
        return b
    if not 1 <= sigma_ms <= 65535 or not 0 <= hops <= 255 or not 0 <= utc_ms < (1 << 32) * 1000:
        raise ValueError("ora del BEACON fuori campo")
    b += struct.pack(">IHHB", utc_ms // 1000, utc_ms % 1000, sigma_ms, hops)
    if win_in is None and win_len is None:
        return b
    if win_in is None or win_len is None or not 0 <= win_in <= 255 or not 0 <= win_len <= 255:
        raise ValueError("annuncio della finestra: servono tutti e due i campi, 0-255")
    return b + bytes([win_in, win_len])


def _mesh(sub, body):
    return bytes([(VERSION << 4) | T_MESH, SUB[sub]]) + body


def _s8(v):
    return struct.pack("b", max(-128, min(127, int(round(v)))))


def enc_poll(caller, target):
    return _mesh("POLL", pack_call(caller) + pack_call(target))


def enc_poll_reply(call, pos, rssi, snr, rung_mask, codes, mem_kb):
    """Livello 2: nominativo, posizione, rapporto di segnale del POLL appena sentito, capacita'."""
    return _mesh("POLL_REPLY", pack_call(call) + pack_pos(pos) + _s8(rssi) + _s8(snr) + struct.pack(">HBH", rung_mask, codes, mem_kb))


def enc_req_relay(obj, origin, dest, size):
    return _mesh("REQ_RELAY", struct.pack(">I", obj) + pack_call(origin) + pack_call(dest) + size.to_bytes(3, "big"))


NOT_HEARD = 255


def enc_offer_relay(obj, call, pos, rung_src, rung_dst, margin_src, margin_dst, codes, mem_kb):
    """Un candidato ripetitore: gradino massimo verso mittente e destinatario (un byte ciascuno, 255 = non sentito: lo spazio per altri gradini e profili c'e'),
    i due margini in dB, i codici, la memoria. `obj` e' l'identificativo (si usa la parte a 16 bit)."""
    return _mesh("OFFER_RELAY", struct.pack(">H", short_id(obj)) + pack_call(call) + pack_pos(pos) + bytes([rung_src & 255, rung_dst & 255]) +
                 _s8(margin_src) + _s8(margin_dst) + bytes([codes]) + struct.pack(">H", mem_kb))


def enc_node_info(call, node_id, service_khz, caps):
    """NODO (identificazione di un nodo fisso): nominativo, identificativo (0-255, quello del VOTO), frequenza del suo canale di servizio in kHz e capacita'
    (bit 0: puo' votare a 2 m, bit 1: puo' votare a 70 cm). Servono a sapere con quali vicini si vota: due nodi votano solo sullo stesso canale. 14 byte."""
    return _mesh("NODE_INFO", pack_call(call) + struct.pack(">BIB", node_id & 0xFF, int(service_khz), caps & 0xFF))


FORZA_DA_MOBILE, FORZA_DA_NODO = 0, 1


def enc_forza_img(call, origine, richiesta):
    """Richiesta a un nodo di trasmettere un'immagine, da una mobile V3 (origine 0) o da un altro nodo V3 (origine 1). Il nodo la accetta solo se la sua configurazione lo consente
    per quell'origine (forza_v3_da) e mai a QSO v2 in corso. richiesta = numero della richiesta (16 bit). 11 byte."""
    return _mesh("FORZA_IMG", pack_call(call) + struct.pack(">BH", origine & 0xFF, richiesta & 0xFFFF))


def enc_group(obj, code, rung, k_symbols, symbol_size, seed, start_utc, members, mode=MODE_TWO_PHASE, guard_ms=0, rev=0):
    """members = [(nominativo, stato ADMIT/EXCLUDE/RESERVE, turno 0-63)]. start_utc in secondi Unix (32 bit).
    Dal 30/11/2026 dopo il numero di membri ci sono 3 byte: modalita' (MODE_TWO_PHASE / MODE_PINGPONG), guardia in unita' di 10 ms (5 sigma dell'orologio del peggiore dei membri) e
    revisione (0 al primo invio; +1 a ogni aggiornamento, per esempio dopo la caduta di un ripetitore). Il frame passa da 16 + 7n a 19 + 7n byte."""
    if not 0 <= rev <= 255 or not 0 <= guard_ms <= 2550:
        raise ValueError("revisione 0-255, guardia 0-2550 ms")
    b = struct.pack(">HBBHBHI", short_id(obj), code, rung, k_symbols, symbol_size, seed, int(start_utc)) + bytes([len(members), mode & 0xFF, (guard_ms + 9) // 10, rev])
    for call, state, turn in members:
        b += pack_call(call) + bytes([(turn & 63) << 2 | (state & 3)])
    return _mesh("GROUP", b)


def group_admit(members):
    """I membri AMMESSI nell'ordine dei turni: la posizione e' il loro gruppo (pari/dispari) nel ping-pong e il loro numero per l'assegnazione dei pezzi."""
    return [c for c, st, turn in sorted(members, key=lambda m: m[2]) if st == ADMIT]


def piece_owner(p, n_admit):
    """Posizione (0..n_admit-1) fra gli AMMESSI del membro che rilancia il pezzo p: i pezzi alternano i due gruppi (posizione pari / dispari) e dentro il gruppo ruotano i membri."""
    mem = [j for j in range(n_admit) if j % 2 == p % 2] or list(range(n_admit))
    return mem[(p // 2) % len(mem)]


def scegli_modalita(n_admit, si_coprono):
    """Regola dell'autore (30/11/2026): ping-pong se ci sono almeno 3 ripetitori ammessi e nessuna coppia si copre (il frame di S verrebbe coperto), altrimenti due fasi."""
    return MODE_PINGPONG if n_admit >= 3 and not si_coprono else MODE_TWO_PHASE


def enc_have(obj, rev, base, bitmap64, rssi=0, snr=0, loss_pct=0):
    """HAVE (30/11/2026, 14/10, 18 byte): un ripetitore dice al mittente cosa ha, nel proprio slot dopo ogni finestra (lo slot e' la posizione nell'elenco del GRUPPO).
    obj = identificativo (16 bit bassi), rev = revisione del GRUPPO che il ripetitore sta seguendo, base = indice del primo BLOCCO (un frame DATA) di sua competenza che gli manca,
    bitmap64 = un bit per blocco da `base` (1 = ricevuto; bit piu' alto = il blocco `base`), RSSI e SNR con cui ha sentito il mittente nella finestra e perdita % della finestra."""
    return _mesh("HAVE", struct.pack(">HBHQ", short_id(obj), rev & 0xFF, base & 0xFFFF, bitmap64 & 0xFFFFFFFFFFFFFFFF) + _s8(rssi) + _s8(snr) + bytes([max(0, min(100, int(loss_pct)))]))


TEXT_MAX = 150


# ----------------------------------------------------------------------------------------------------------- VOCE (voce diretta fra due mobili, 03/12/2026)
VOCE_START, VOCE_LAST = 1, 2          # flag del frame VOCE; i bit 2-4 sono il modo (0 = 3200 a R5 = modo S, 1 = 1200 a R7, 2 = 700C a R8, 3 = G.711 a R1, 4 = G.711 a R0)
VOCE_MODE_SHIFT = 2


VOCE_SESS_CHIAMA, VOCE_SESS_RISPONDE, VOCE_SESS_CONFERMA, VOCE_SESS_ESCI = 1, 2, 3, 4
VOCE_SESS_CQ = 5            # annuncio della ricerca automatica (11/12/2026): destinatario «CQ», nessuna risposta; chi sente aggiunge la stazione all'elenco


def enc_voce_sess(kind, frm, to, pos, rssi=0, snr=0, mode=0):
    """VOCE_SESS (14/14, 05/12/2026): la sessione della voce diretta V3 a R10. Corpo (23 byte): tipo (1 CHIAMA, 2 RISPONDE, 3 CONFERMA, 4 ESCI), chi manda (6), a chi (6), posizione (7),
    RSSI e SNR con cui ha sentito il frame precedente (2) e modo proposto o scelto (1). La chiamata e la risposta portano nominativo e posizione, sempre."""
    if kind not in (1, 2, 3, 4, 5) or not 0 <= mode <= 7:
        raise ValueError("tipo 1-4, modo 0-7")
    return _mesh("VOCE_SESS", bytes([kind]) + pack_call(frm) + pack_call(to) + pack_pos(pos) + _s8(rssi) + _s8(snr) + bytes([mode]))


def enc_voce_cq(frm, pos, utc_ms=None, sigma_ms=1, hops=0):
    """L'annuncio CQ della ricerca automatica (VOCE_SESS tipo 5, destinatario «CQ»), con l'ora UTC dell'inizio della trasmissione se c'e' (11/12/2026): 9 byte in piu' in coda,
    secondi Unix (4), millisecondi (2), incertezza in ms (2), salti (1), come nel BEACON con l'ora."""
    b = enc_voce_sess(VOCE_SESS_CQ, frm, "CQ", pos)
    if utc_ms is None:
        return b
    if sigma_ms < 1 or sigma_ms > 65535 or not 0 <= hops <= 255 or not 0 <= utc_ms < (1 << 32) * 1000:
        raise ValueError("ora del CQ")
    return b + struct.pack(">IHHB", utc_ms // 1000, utc_ms % 1000, sigma_ms, hops)


def enc_voce(mode, seq, payload, start=False, last=False, call=None, pos=None, rssi=0, snr=0, loss_pct=0, proposed=0, heard=0):
    """VOCE (14/13): un pacchetto di voce della voce diretta. Corpo: flag (bit 0 START, bit 1 ultimo pacchetto, bit 2-4 modo), sequenza a 8 bit (0 nel primo pacchetto di ogni over),
    poi, solo con START, 18 byte: nominativo (6), posizione (7) e rapporto di ricezione dell'over precedente (5: RSSI, SNR, perdita %, modo proposto, pacchetti sentiti); infine l'audio Codec2."""
    if not 0 <= mode <= 7 or not 0 <= seq <= 255 or not 0 <= proposed <= 7 or not 0 <= heard <= 255:
        raise ValueError("modo 0-7, sequenza 0-255")
    flags = (VOCE_START if start else 0) | (VOCE_LAST if last else 0) | mode << VOCE_MODE_SHIFT
    body = bytes([flags, seq])
    if start:
        if call is None or pos is None:
            raise ValueError("il primo pacchetto di un over porta nominativo e posizione (sempre)")
        body += pack_call(call) + pack_pos(pos) + _s8(rssi) + _s8(snr) + bytes([max(0, min(100, int(loss_pct))), proposed, heard])
    return _mesh("VOCE", body + bytes(payload))


def valid_text(t):
    """Testo predeterminato (come nella V2, modo 7): 1-150 caratteri ASCII stampabili 0x20-0x7E, senza le parentesi graffe (sullo stesso testo viaggiano anche le reti a pacchetto)."""
    return isinstance(t, str) and 1 <= len(t) <= TEXT_MAX and all(0x20 <= ord(c) <= 0x7E and c not in "{}" for c in t)


def enc_testo(call, pos, ident, text):
    """TESTO (14/12): testo breve inviabile dal dispositivo mobile senza telefono, GPS, NTP, orologio ne' sessione (decisione del 02/12/2026). Corpo: nominativo compatto (6),
    posizione (7: locatore o GPS salvato, sempre presente), identificativo dell'invio (1: la doppia copia porta lo stesso), lunghezza (1) e testo ASCII. Fino a 167 byte in tutto."""
    if not valid_text(text):
        raise ValueError("testo non valido (1-150 caratteri ASCII stampabili, senza graffe)")
    if not 0 <= ident <= 255:
        raise ValueError("identificativo 0-255")
    return _mesh("TESTO", pack_call(call) + pack_pos(pos) + bytes([ident, len(text)]) + text.encode("ascii"))


# ---------------------------------------------------------------------------------------------------------------- MSG e MSG_ACK (STUDIO del 22/12/2026: docs/messaggi-testo-v3.md)
# Messaggio di testo della chat come PACCHETTO AUTONOMO (non sessione dati): destinatario («CQ» = a tutti), UTF-8, richiesta di ACK, copia a R5/R10/R11, «via nodo». Niente provato su schede.
MSG_TEXT_MAX = 140                      # byte UTF-8 del testo
MSG_F_RELAYED = 32   # bit 5 (25/12/2026): ripetuto da un nodo (senza campo nodo)
MSG_F_ACK, MSG_F_VIA, MSG_RUNG_SHIFT, MSG_F_MESHCOM = 1, 2, 2, 16   # flag: bit 0 ACK richiesto, bit 1 via nodo (segue il nominativo del nodo), bit 2-3 gradino di questa copia (0 R5, 1 R10, 2 R11), bit 4 MODO COMPATIBILE MESHCOM (testo ASCII, 150 caratteri, senza graffe: puo' andare anche sulla rete MeshCom), bit 5-7 a zero
MSG_RUNGS = {"R5": 0, "R10": 1, "R11": 2}
MSG_HEARD = {"R5": 1, "R10": 2, "R11": 4}        # maschera «gradini sentiti» dell'ACK


def valid_msg_text(t):
    """Testo del messaggio: 1-140 byte UTF-8, senza caratteri di controllo (ammesso solo l'a capo \\n), senza i controlli C1 (0x80-0x9F) e senza DEL."""
    if not isinstance(t, str) or not t:
        return False
    try:
        b = t.encode("utf-8")
    except UnicodeEncodeError:
        return False
    return len(b) <= MSG_TEXT_MAX and all(not (ord(c) < 0x20 and c != "\n") and not (0x7F <= ord(c) <= 0x9F) for c in t)


def valid_msg_bytes(b):
    """Come valid_msg_text ma sui byte: un UTF-8 malformato (sovrapposizioni, surrogati, oltre U+10FFFF) non e' valido."""
    try:
        return valid_msg_text(bytes(b).decode("utf-8", "strict"))
    except UnicodeDecodeError:
        return False


def enc_msg(frm, to, pos, ident, text, ack=False, rung="R10", via=None, meshcom=False, relayed=False):
    """MSG (14/15): mittente (6), destinatario (6; «CQ» = a tutti, senza ACK), posizione (7, sempre), identificativo (1), flag (1), [nodo (6) se via], lunghezza (1), testo UTF-8 (con meshcom=True: ASCII, fino a 150 caratteri)."""
    if meshcom:
        if not valid_text(text):          # modo compatibile MeshCom (22/12/2026): le regole del testo della v2 / di MeshCom: 1-150 caratteri ASCII stampabili, senza graffe (docs/meshcom-v3.md)
            raise ValueError("testo non compatibile MeshCom (1-150 caratteri ASCII stampabili, senza graffe)")
    elif not valid_msg_text(text):
        raise ValueError("testo non valido (1-140 byte UTF-8, niente caratteri di controllo)")
    if not 0 <= ident <= 255 or rung not in MSG_RUNGS:
        raise ValueError("identificativo 0-255, gradino R5, R10 o R11")
    if to.upper() == "CQ" and ack:
        raise ValueError("un CQ non ha ACK (puo' andare via nodo: i nodi lo ridistribuiscono, 25/12/2026)")
    if relayed and via:
        raise ValueError("un frame ripetuto dal nodo non porta il campo nodo")
    flags = (MSG_F_ACK if ack else 0) | (MSG_F_VIA if via else 0) | (MSG_F_MESHCOM if meshcom else 0) | (MSG_F_RELAYED if relayed else 0) | (MSG_RUNGS[rung] << MSG_RUNG_SHIFT)
    tb = text.encode("utf-8")
    return _mesh("MSG", pack_call(frm) + pack_call(to) + pack_pos(pos) + bytes([ident, flags]) + (pack_call(via) if via else b"") + bytes([len(tb)]) + tb)


def enc_obj_phone(frm, to, crc):
    """OBJ_PHONE (14/17, 18 byte, 25/12/2026): «il TELEFONO di `frm` ha salvato l'oggetto (immagine/file) con questo CRC32 mandato da `to`»: chi conferma (6), a chi (6), CRC32 (4, big endian)."""
    if not 0 <= crc <= 0xFFFFFFFF:
        raise ValueError("CRC32")
    return _mesh("OBJ_PHONE", pack_call(frm) + pack_call(to) + struct.pack(">I", crc))


def enc_msg_ack(frm, to, ident, heard, rssi, snr, phone=False, net=0):
    """MSG_ACK (14/16, 18 byte): chi conferma (6), a chi (6), identificativo (1), gradini sentiti (1: bit 0 R5, 1 R10, 2 R11), RSSI e SNR (con segno)."""
    if not 0 <= ident <= 255 or not 1 <= heard <= 7:
        raise ValueError("identificativo 0-255, gradini sentiti 1-7")
    # bit 3 del byte dei gradini (25/12/2026): 1 = «il TELEFONO del destinatario ha salvato il messaggio» (secondo ACK); i bit 4-7 restano a zero. Un decodificatore vecchio rifiuta il frame (byte > 7).
    # nibble alto (25/12/2026): `net`, solo negli ACK del nodo al mittente di un messaggio via nodo: 0 nessuna informazione, 1 destinatario sentito da meno di 10 minuti, 2-7 fasce di eta' (30 min, 1 h, 3 h, 6 h, 12 h, 24 h), 14 non trovata in rete
    if not 0 <= net <= 15:
        raise ValueError("net 0-15")
    return _mesh("MSG_ACK", pack_call(frm) + pack_call(to) + bytes([ident, heard | (8 if phone else 0) | (net << 4)]) + _s8(rssi) + _s8(snr))


GRAFO_SENDER, GRAFO_DEST = 254, 255      # posizioni riservate nella GRAFO: il mittente e il destinatario (i ripetitori hanno la posizione dell'elenco, 0-63)


def enc_grafo(obj, rev, entries):
    """GRAFO (1/12/2026, 14/11, 4 + 3n byte): dopo il giro di ascolto ogni membro dice al mittente chi ha sentito e a che livello. entries = [(posizione, RSSI, SNR)]: posizione nell'elenco del
    GRUPPO provvisorio (0-63), 254 = il mittente, 255 = il destinatario. RSSI e SNR sono quelli del BEACON di quella stazione nel suo slot. Al massimo 66 voci."""
    if len(entries) > 66:
        raise ValueError("troppe voci")
    b = struct.pack(">HBB", short_id(obj), rev & 0xFF, len(entries))
    for pos, rssi, snr in entries:
        b += bytes([pos & 0xFF]) + _s8(rssi) + _s8(snr)
    return _mesh("GRAFO", b)


def have_pack(held, mine, nblocks):
    """Da un insieme di blocchi tenuti e dalla funzione `mine(b)` (il blocco e' di competenza di questo ripetitore) ricava (base, bitmap): base = primo blocco di sua competenza che
    manca (nblocks se non ne manca nessuno), bitmap = i 64 blocchi da base (1 = tenuto, di chiunque sia la competenza)."""
    base = next((b for b in range(nblocks) if mine(b) and b not in held), nblocks)
    bm = 0
    for i in range(64):
        if base + i < nblocks and (base + i) in held:
            bm |= 1 << (63 - i)
    return base, bm


def have_unpack(base, bitmap64, nblocks, mine=None):
    """L'insieme dei blocchi che la HAVE dice tenuti: i bit della mappa da `base` e, se chi legge conosce la competenza (`mine(b)`), anche tutti i blocchi di competenza prima di `base`
    (per definizione di base sono tenuti). Gli altri blocchi prima di `base` sono ignoti."""
    held = {base + i for i in range(64) if base + i < nblocks and bitmap64 >> (63 - i) & 1}
    if mine is not None:
        held |= {b for b in range(min(base, nblocks)) if mine(b)}
    return held


def enc_group_ack(obj, veto_call=None, rung=0):
    """Conferma del destinatario; con veto_call il destinatario non sente quel membro al gradino scelto."""
    if veto_call is None:
        return _mesh("GROUP_ACK", struct.pack(">HBB", short_id(obj), 0, rung))
    return _mesh("GROUP_ACK", struct.pack(">HBB", short_id(obj), 1, rung) + pack_call(veto_call))


def enc_vote(call, session, margin_db, node_id):
    """VOTO (isofrequenza, vedi docs/voting-isofrequenza.md): un nodo che ha decodificato la prima trasmissione di `call` (sessione `session`) dichiara il proprio margine
    in dB e il proprio identificativo (0-255). Va sul canale di servizio fra i nodi, in uno slot per nodo. 12 byte."""
    return _mesh("VOTE", pack_call(call) + struct.pack(">H", session & 0xFFFF) + _s8(margin_db) + bytes([node_id & 0xFF]))


def enc_band_set(session, profile, channel, rung, k, repeat, mode=BAND_AT_ACK, start_utc=0):
    """Proposta di cambio di banda (come il MODE-SET, ma verso un altro profilo fisico, per esempio 2,4 GHz). Si manda sulla banda attuale, ripetuta.
    profile = profilo fisico, channel = indice nella tabella dei canali del profilo, rung = gradino nel profilo, k = pezzi per frame DATA, mode/start_utc = quando."""
    return _mesh("BAND_SET", struct.pack(">HBBBBBBI", session & 0xFFFF, profile, channel, rung, k, repeat, mode, int(start_utc)))


def enc_band_set_freq(session, profile, freq_khz, rung, k, repeat, mode=BAND_AT_ACK, start_utc=0):
    """Come BAND-SET, ma con la FREQUENZA in kHz al posto dell'indice del canale: serve quando le due stazioni hanno tabelle dei canali diverse
    (le frequenze sono liberamente configurabili nel firmware). 17 byte."""
    return _mesh("BAND_SET_FREQ", struct.pack(">HBIBBBBI", session & 0xFFFF, profile, int(freq_khz), rung, k, repeat, mode, int(start_utc)))


RSSI_UNKNOWN = -128


def enc_band_ack_freq(session, profile, freq_khz, rssi_dbm=RSSI_UNKNOWN):
    """Conferma del BAND-SET con frequenza esplicita, oppure CONTROPROPOSTA: il ricevitore, che ha scansionato i canali (modo RSSI del modulo), mette la frequenza che preferisce
    e l'RSSI misurato su di essa (-128 = non misurato). Se la frequenza e' diversa da quella proposta, il mittente la conferma con un nuovo BAND-SET-FREQ. 10 byte."""
    return _mesh("BAND_ACK_FREQ", struct.pack(">HBIb", session & 0xFFFF, profile, int(freq_khz), max(-128, min(127, int(rssi_dbm)))))


def enc_band_ack(session, profile, channel):
    """Conferma sulla banda attuale: l'altra stazione ha il profilo e prova il canale."""
    return _mesh("BAND_ACK", struct.pack(">HBB", session & 0xFFFF, profile, channel))


def enc_band_back(session, reason):
    """Ritorno alla banda base (informativo: chi non sente piu' nulla ci torna da solo allo scadere del timer)."""
    return _mesh("BAND_BACK", struct.pack(">HB", session & 0xFFFF, reason))


# Comandi del SYSOP via radio nel frame V3 (decisione del 02/12/2026): stessa chiave, stessa firma (HMAC-SHA256 a 8 byte) e stessa struttura dei comandi del modo 5 della V2, che restano
# com'erano e che il nodo V3 serve sulla voce V2. Codici 1-7 = quelli della V2 con gli stessi parametri e gli stessi esiti; 16 e seguenti = comandi del V3.
SYSOP_STATO, SYSOP_SPEGNI, SYSOP_RIACCENDI, SYSOP_SPEGNI_A_TEMPO, SYSOP_RIAVVIA, SYSOP_IDENTIFICA, SYSOP_POTENZA = 1, 2, 3, 4, 5, 6, 7
SYSOP_LOCK_V2, SYSOP_UNLOCK, SYSOP_SET_ATTESA, SYSOP_SET_FORZA_V3 = 16, 17, 18, 19
SYSOP_STATO_ESTESO, SYSOP_FREQ_V3, SYSOP_GRADINO_V3 = 20, 21, 22
SYSOP_ESITO_OK, SYSOP_ESITO_PARAM, SYSOP_ESITO_SCONOSCIUTO, SYSOP_ESITO_NON_CONSENTITO, SYSOP_ESITO_CONTATORE = 0, 1, 2, 3, 4      # come nella V2
SYSOP_FREQ_BASE_KHZ, SYSOP_FREQ_PASSO_KHZ = 400000, 25      # SYSOP_FREQ_V3: parametro = (kHz - 400000) / 25


def sysop_param_ok(cmd, arg):
    """Parametro valido per il comando (come i controlli del ripetitore della V2: fuori limiti = esito 1)."""
    if cmd in (SYSOP_STATO, SYSOP_SPEGNI, SYSOP_RIACCENDI, SYSOP_RIAVVIA, SYSOP_IDENTIFICA, SYSOP_UNLOCK, SYSOP_LOCK_V2, SYSOP_STATO_ESTESO):
        return arg == 0
    return {SYSOP_SPEGNI_A_TEMPO: 1 <= arg <= 1440, SYSOP_POTENZA: 2 <= arg <= 17, SYSOP_SET_ATTESA: 1 <= arg <= 255, SYSOP_SET_FORZA_V3: 0 <= arg <= 3,
            SYSOP_FREQ_V3: 0 <= arg <= 65535, SYSOP_GRADINO_V3: 0 <= arg <= 14}.get(cmd, False)


def sysop_freq_param(khz):
    if (khz - SYSOP_FREQ_BASE_KHZ) % SYSOP_FREQ_PASSO_KHZ or not 0 <= (khz - SYSOP_FREQ_BASE_KHZ) // SYSOP_FREQ_PASSO_KHZ <= 65535:
        raise ValueError("frequenza a passi di 25 kHz fra 400 e 2038 MHz")
    return (khz - SYSOP_FREQ_BASE_KHZ) // SYSOP_FREQ_PASSO_KHZ


def _mac(key, body):
    return hmac.new(key, body, hashlib.sha256).digest()[:8]


def enc_sysop_risp(key, call, cmd, esito, counter, dati):
    """Risposta a un comando (24 byte): codice | 0x80, esito, contatore del comando, 4 byte di dati; firmata con la stessa chiave. Una volta sola: se il sysop non la vede, ripete il comando."""
    body = pack_call(call) + struct.pack(">BBII", 0x80 | (cmd & 0x7F), esito, counter & 0xFFFFFFFF, dati & 0xFFFFFFFF)
    return _mesh("SYSOP_RISP", body + _mac(key, body))


def verify_sysop_risp(key, frame_bytes):
    d = decode(frame_bytes)
    if d is None or d["nome"] != "SYSOP_RISP":
        return None
    return d if hmac.compare_digest(_mac(key, bytes(frame_bytes[2:18])), d["mac"]) else None


def enc_sysop_testo(key, call, slot, counter, text):
    """Imposta un testo da remoto (non entra nei 23 byte del comando): slot 0 = testo di identificazione del nodo, 1-5 = testi predeterminati. Firmato; stesso contatore dei comandi."""
    if not 0 <= slot <= 5 or not valid_text(text):
        raise ValueError("slot 0-5 e testo valido (1-150 caratteri ASCII stampabili, senza graffe)")
    body = pack_call(call) + struct.pack(">BIB", slot, counter & 0xFFFFFFFF, len(text)) + text.encode("ascii")
    return _mesh("SYSOP_TESTO", body + _mac(key, body))


def verify_sysop_testo(key, frame_bytes, last_counter):
    d = decode(frame_bytes)
    if d is None or d["nome"] != "SYSOP_TESTO":
        return None
    body = bytes(frame_bytes[2:14 + len(d["text"])])
    if not hmac.compare_digest(_mac(key, body), d["mac"]) or d["counter"] <= last_counter:
        return None
    return d


def _sysop_body(call, cmd, arg, counter):
    return pack_call(call) + struct.pack(">BHI", cmd & 0xFF, arg & 0xFFFF, counter & 0xFFFFFFFF)


def enc_sysop(key, call, cmd, arg, counter):
    """Comando del SYSOP via radio, FIRMATO (HMAC-SHA256 troncato a 8 byte, chiave condivisa come i comandi del sysop della v2) e con contatore anti-ripetizione.
    cmd: 1 blocca il nodo in v2, 2 sblocca, 3 imposta l'attesa a fine QSO (arg = minuti 1-255), 4 consente il comando forzato (arg: bit 0 mobile V3, bit 1 altro nodo V3). 23 byte.
    E' un frame V3: non modifica i comandi del sysop della v2."""
    body = _sysop_body(call, cmd, arg, counter)
    return _mesh("SYSOP", body + hmac.new(key, body, hashlib.sha256).digest()[:8])


def verify_sysop(key, frame_bytes, last_counter):
    """Ritorna il dizionario del comando se la firma e' valida e il contatore e' maggiore dell'ultimo accettato; altrimenti None."""
    d = decode(frame_bytes)
    if d is None or d["nome"] != "SYSOP":
        return None
    body = bytes(frame_bytes[2:15])                 # la firma e' sui byte come sono arrivati (un nominativo scritto in modo non canonico non passa)
    if len(frame_bytes) != 23 or not hmac.compare_digest(hmac.new(key, body, hashlib.sha256).digest()[:8], d["mac"]) or d["counter"] <= last_counter:
        return None
    return d


# ------------------------------------------------------------------------------------------------ reflector V3 (docs/reflector-v3.md)
ESITO_CONSEGNATO, ESITO_NON_TROVATO, ESITO_RIFIUTATO = 0, 1, 2


def enc_refl_annuncio(entries):
    """Un nodo gateway V3 dice al reflector quali stazioni sente nella sua zona radio: [(nominativo, eta' in secondi)], fino a 20 voci. Frame sul collegamento Internet,
    mai in radio."""
    entries = list(entries)[:20]
    return _mesh("REFL_ANNUNCIO", bytes([len(entries)]) + b"".join(pack_call(c) + struct.pack(">H", min(a, 65535)) for c, a in entries))


def enc_refl_inoltro(dest, src, ttl, inner):
    """Busta per far arrivare un frame V3 `inner` (OFFER, DATA, STATUS...) alla stazione `dest` attraverso il nodo che la sente. Il reflector la manda al gateway che ha `dest`
    nel proprio annuncio. ttl scende a ogni passaggio."""
    if len(inner) > 235:
        raise ValueError("frame troppo lungo per un datagramma")
    return _mesh("REFL_INOLTRO", pack_call(dest) + pack_call(src) + bytes([ttl & 0xFF]) + bytes(inner))


def enc_refl_esito(dest, code):
    return _mesh("REFL_ESITO", pack_call(dest) + bytes([code]))


def vote_winner(votes):
    """votes = [(margine_dB, id_nodo)]: vince il margine piu' alto; a parita' l'identificativo piu' basso. Ritorna l'id vincente."""
    return min(votes, key=lambda v: (-v[0], v[1]))[1]


def decode(b):
    """Decodifica BEACON o MESH. Ritorna un dizionario o None."""
    if len(b) < 3 or (b[0] >> 4) != VERSION:
        return None
    t = b[0] & 15
    try:
        if t == T_BEACON:
            if len(b) not in (7, 16, 18):
                return None
            d = {"nome": "BEACON", "call": unpack_call(b[1:7]), "len": len(b)}
            if len(b) in (16, 18):
                sec, ms, sg, hp = struct.unpack(">IHHB", b[7:16])
                if ms > 999 or sg == 0:
                    return None
                d.update(utc_ms=sec * 1000 + ms, sigma_ms=sg, hops=hp)
                if len(b) == 18:
                    d.update(win_in=b[16], win_len=b[17])
            return d
        if t != T_MESH or b[1] not in SUBNAME:
            return None
        d = {"nome": SUBNAME[b[1]], "len": len(b)}
        x = b[2:]
        n = d["nome"]
        if n == "VOCE":
            if len(x) < 2:
                return None
            fl, sq = x[0], x[1]
            d.update(start=bool(fl & VOCE_START), last=bool(fl & VOCE_LAST), mode=(fl >> VOCE_MODE_SHIFT) & 7, seq=sq)
            if fl & 0xE0:
                return None                                    # bit riservati a zero
            o = 2
            if fl & VOCE_START:
                if len(x) < 2 + 18:
                    return None
                d.update(call=unpack_call(x[2:8]), pos=unpack_pos(x[8:15]), rssi=struct.unpack("b", x[15:16])[0], snr=struct.unpack("b", x[16:17])[0], loss_pct=x[17], proposed=x[18], heard=x[19])
                o = 20
                if d["loss_pct"] > 100 or d["proposed"] > 7:
                    return None
            d["payload"] = bytes(x[o:])
        elif n == "VOCE_SESS":
            if not (len(x) == 23 or (len(x) == 32 and x[0] == VOCE_SESS_CQ)) or x[0] not in (1, 2, 3, 4, 5) or x[22] > 7:
                return None
            try:
                d.update(kind=x[0], frm=unpack_call(x[1:7]), to=unpack_call(x[7:13]), pos=unpack_pos(x[13:20]), rssi=struct.unpack("b", x[20:21])[0], snr=struct.unpack("b", x[21:22])[0], mode=x[22], utc_ms=None, sigma_ms=0, hops=0)
                if len(x) == 32:
                    sec, ms, sg, hp = struct.unpack(">IHHB", x[23:32])
                    if ms > 999 or sg == 0:
                        return None
                    d.update(utc_ms=sec * 1000 + ms, sigma_ms=sg, hops=hp)
            except ValueError:
                return None
        elif n == "TESTO":
            if len(x) < 15 or len(x) != 15 + x[14]:
                return None
            txt = x[15:].decode("ascii", "replace")
            if not valid_text(txt):
                return None
            d.update(call=unpack_call(x[0:6]), pos=unpack_pos(x[6:13]), ident=x[13], text=txt)
        elif n == "MSG":
            if len(x) < 22:
                return None
            fl = x[20]
            via = bool(fl & MSG_F_VIA)
            base = 21 + (6 if via else 0)
            if fl & 0xC0 or (fl & MSG_F_RELAYED and via) or (fl >> MSG_RUNG_SHIFT) & 3 == 3 or len(x) < base + 1 or len(x) != base + 1 + x[base]:
                return None
            tb = bytes(x[base + 1:])
            mc = bool(fl & MSG_F_MESHCOM)
            if mc:
                if not tb.isascii() or not valid_text(tb.decode("ascii")):
                    return None
            elif not valid_msg_bytes(tb):
                return None
            frm, to = unpack_call(x[0:6]), unpack_call(x[6:12])
            if not frm or not to or (to == "CQ" and fl & MSG_F_ACK):
                return None
            d.update(frm=frm, to=to, pos=unpack_pos(x[12:19]), ident=x[19], ack=bool(fl & MSG_F_ACK), rung=("R5", "R10", "R11")[(fl >> MSG_RUNG_SHIFT) & 3], meshcom=mc, relayed=bool(fl & MSG_F_RELAYED), via=unpack_call(x[21:27]) if via else None, text=tb.decode("utf-8"))
        elif n == "OBJ_PHONE":
            if len(x) != 16:
                return None
            frm, to = unpack_call(x[0:6]), unpack_call(x[6:12])
            if not frm or not to:
                return None
            d.update(frm=frm, to=to, crc=struct.unpack(">I", x[12:16])[0])
        elif n == "MSG_ACK":
            if len(x) != 16 or not 1 <= (x[13] & 7):       # bit 3 = telefono, bit 4-7 = net (25/12/2026)
                return None
            frm, to = unpack_call(x[0:6]), unpack_call(x[6:12])
            if not frm or not to:
                return None
            d.update(frm=frm, to=to, ident=x[12], heard=x[13] & 7, phone=bool(x[13] & 8), net=x[13] >> 4, rssi=struct.unpack("b", x[14:15])[0], snr=struct.unpack("b", x[15:16])[0])
        elif n == "POLL":
            d.update(caller=unpack_call(x[0:6]), target=unpack_call(x[6:12]))
        elif n == "POLL_REPLY":
            d.update(call=unpack_call(x[0:6]), pos=unpack_pos(x[6:13]), rssi=struct.unpack("b", x[13:14])[0], snr=struct.unpack("b", x[14:15])[0])
            d["rung_mask"], d["codes"], d["mem_kb"] = struct.unpack(">HBH", x[15:20])
        elif n == "REQ_RELAY":
            d.update(obj=struct.unpack(">I", x[0:4])[0], origin=unpack_call(x[4:10]), dest=unpack_call(x[10:16]), size=int.from_bytes(x[16:19], "big"))
        elif n == "OFFER_RELAY":
            d.update(obj=struct.unpack(">H", x[0:2])[0], call=unpack_call(x[2:8]), pos=unpack_pos(x[8:15]), rung_src=x[15], rung_dst=x[16],
                     margin_src=struct.unpack("b", x[17:18])[0], margin_dst=struct.unpack("b", x[18:19])[0], codes=x[19], mem_kb=struct.unpack(">H", x[20:22])[0])
        elif n == "GROUP":
            d["obj"], d["code"], d["rung"], d["k"], d["symbol_size"], d["seed"], d["start"] = struct.unpack(">HBBHBHI", x[:13])
            cnt = x[13]
            d["mode"], d["guard_ms"], d["rev"] = x[14], x[15] * 10, x[16]
            if len(x) < 17 + 7 * cnt:
                return None
            d["members"] = [(unpack_call(x[17 + 7 * i:23 + 7 * i]), x[23 + 7 * i] & 3, x[23 + 7 * i] >> 2) for i in range(cnt)]
        elif n == "REFL_ANNUNCIO":
            cnt = x[0]
            d["entries"] = [(unpack_call(x[1 + 8 * i:7 + 8 * i]), struct.unpack(">H", x[7 + 8 * i:9 + 8 * i])[0]) for i in range(cnt)]
            if len(x) < 1 + 8 * cnt:
                return None
        elif n == "REFL_INOLTRO":
            d["dest"], d["src"], d["ttl"] = unpack_call(x[0:6]), unpack_call(x[6:12]), x[12]
            d["inner"] = bytes(x[13:])
        elif n == "REFL_ESITO":
            d["dest"], d["code"] = unpack_call(x[0:6]), x[6]
        elif n == "SYSOP":
            d["call"] = unpack_call(x[0:6])
            d["cmd"], d["arg"], d["counter"] = struct.unpack(">BHI", x[6:13])
            d["mac"] = bytes(x[13:21])
        elif n == "SYSOP_RISP":
            if len(x) != 24 or not x[6] & 0x80:
                return None
            d["call"] = unpack_call(x[0:6])
            d["cmd"] = x[6] & 0x7F
            d["esito"] = x[7]
            d["counter"], d["dati"] = struct.unpack(">II", x[8:16])
            d["mac"] = bytes(x[16:24])
        elif n == "SYSOP_TESTO":
            if len(x) < 6 + 1 + 4 + 1 + 8 or len(x) != 12 + x[11] + 8:
                return None
            txt = x[12:12 + x[11]].decode("ascii", "replace")
            if not valid_text(txt) or x[6] > 5:
                return None
            d["call"] = unpack_call(x[0:6])
            d["slot"] = x[6]
            d["counter"] = struct.unpack(">I", x[7:11])[0]
            d["text"] = txt
            d["mac"] = bytes(x[12 + x[11]:])
        elif n == "FORZA_IMG":
            d["call"] = unpack_call(x[0:6])
            d["origine"], d["richiesta"] = struct.unpack(">BH", x[6:9])
        elif n == "NODE_INFO":
            d["call"] = unpack_call(x[0:6])
            d["node"], d["service_khz"], d["caps"] = struct.unpack(">BIB", x[6:12])
        elif n == "VOTE":
            d.update(call=unpack_call(x[0:6]), session=struct.unpack(">H", x[6:8])[0], margin=struct.unpack("b", x[8:9])[0], node=x[9])
        elif n == "BAND_SET":
            d["session"], d["profile"], d["channel"], d["rung"], d["k"], d["repeat"], d["mode"], d["start"] = struct.unpack(">HBBBBBBI", x[:12])
        elif n == "BAND_SET_FREQ":
            d["session"], d["profile"], d["freq_khz"], d["rung"], d["k"], d["repeat"], d["mode"], d["start"] = struct.unpack(">HBIBBBBI", x[:15])
        elif n == "BAND_ACK_FREQ":
            d["session"], d["profile"], d["freq_khz"], d["rssi_dbm"] = struct.unpack(">HBIb", x[:8])
        elif n == "BAND_ACK":
            d["session"], d["profile"], d["channel"] = struct.unpack(">HBB", x[:4])
        elif n == "BAND_BACK":
            d["session"], d["reason"] = struct.unpack(">HB", x[:3])
        elif n == "GRAFO":
            cnt = x[3]
            if len(x) != 4 + 3 * cnt:
                return None
            d.update(obj=struct.unpack(">H", x[0:2])[0], rev=x[2], entries=[(x[4 + 3 * i], struct.unpack("b", x[5 + 3 * i:6 + 3 * i])[0], struct.unpack("b", x[6 + 3 * i:7 + 3 * i])[0]) for i in range(cnt)])
        elif n == "HAVE":
            if len(x) != 16:
                return None
            d.update(obj=struct.unpack(">H", x[0:2])[0], rev=x[2], base=struct.unpack(">H", x[3:5])[0], bitmap=struct.unpack(">Q", x[5:13])[0],
                     rssi=struct.unpack("b", x[13:14])[0], snr=struct.unpack("b", x[14:15])[0], loss_pct=x[15])
        elif n == "GROUP_ACK":
            d.update(obj=struct.unpack(">H", x[0:2])[0], veto=bool(x[2]), rung=x[3])
            if x[2]:
                d["veto_call"] = unpack_call(x[4:10])
    except (IndexError, struct.error, ValueError, UnicodeDecodeError):
        return None
    return d


if __name__ == "__main__":
    oid = object_id("IU5HJU", 1)
    pos = {"loc": "JN53ab"}
    esempi = [("BEACON", enc_beacon("IU5HJU")), ("POLL", enc_poll("IU5HJU", "IK5XYZ")), ("POLL-REPLY", enc_poll_reply("IK5XYZ", pos, -118, -7, 0x7FFF, 3, 100)),
              ("RICHIESTA-RIPETITORI", enc_req_relay(oid, "IU5HJU", "IZ5AAA", 20000)), ("OFFERTA", enc_offer_relay(oid, "IK5XYZ", pos, 4, 5, 9, -3, 3, 100)),
              ("GRUPPO (2 membri)", enc_group(oid, CODE_SELECTIVE, 6, 128, 16, 1, 1795000000, [("IK5XYZ", ADMIT, 0), ("IZ5AAA", ADMIT, 1)], MODE_PINGPONG, 250, 0)),
              ("CONFERMA", enc_group_ack(oid, rung=6)), ("VETO", enc_group_ack(oid, "IK5XYZ", 6))]
    for nome, f in esempi:
        print(f"{nome:22s} {len(f):3d} byte  {f.hex()}")
