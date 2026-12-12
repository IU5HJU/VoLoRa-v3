"""Prova di collegamento con moduli radio UART a trasmissione trasparente (per esempio l'Ebyte E28-2G4T27SX a 2,4 GHz).
La prova manda frame numerati incapsulati (tools/uart_frame.py) da un modulo all'altro e conta ricevuti, scartati, tempi e velocita'. Non usa nessuna
funzione particolare del modulo: vale per qualunque radio che porti byte da una seriale all'altra. Provata sul PC con moduli finti (tests/app/test_uartlink.py),
NON con moduli veri."""
import csv
import datetime
import os
import queue
import random
import struct
import sys
import threading
import time

_TOOLS = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
if _TOOLS not in sys.path:        # tools/ in sys.path (prima lo faceva core.py, che si porta dietro altri moduli: cosi' il pacchetto E28 resta piccolo)
    sys.path.insert(0, _TOOLS)
import ebyte_e28 as eb  # noqa: E402
import uart_frame as uf  # noqa: E402

MAGIC = b"VL"
HEADER = struct.Struct(">2sHHI")      # magic, numero, totale, millisecondi di invio (32 bit)
MIN_SIZE = HEADER.size


def make_payload(seq, total, size, t_ms):
    """Payload di prova di `size` byte: intestazione e riempimento che si puo' ricalcolare (per riconoscere i byte rovinati)."""
    size = max(size, MIN_SIZE)
    return HEADER.pack(MAGIC, seq, total, t_ms & 0xFFFFFFFF) + bytes((seq * 31 + i * 7) & 0xFF for i in range(size - HEADER.size))


def check_payload(p):
    """(seq, totale, t_ms) se il payload e' valido, altrimenti None."""
    if len(p) < MIN_SIZE:
        return None
    magic, seq, total, t = HEADER.unpack(p[:HEADER.size])
    if magic != MAGIC or p[HEADER.size:] != bytes((seq * 31 + i * 7) & 0xFF for i in range(len(p) - HEADER.size)):
        return None
    return seq, total, t


class SerialStream:
    """Flusso su una porta seriale vera (pyserial)."""

    def __init__(self, port, baud=9600, parity="N"):
        import serial
        self.s = serial.Serial(port, baud, bytesize=8, parity=parity, stopbits=1, timeout=0.05, write_timeout=5)

    def write(self, b):
        self.s.write(b)
        self.s.flush()

    def read(self, n=256):
        return self.s.read(n)

    def close(self):
        try:
            self.s.close()
        except Exception:  # noqa
            pass


class FakeModulePair:
    """Due estremi di un collegamento radio finto: i byte scritti da una parte arrivano all'altra a pacchetti d'aria di al massimo `air_max` byte, con
    ritardo, velocita' seriale, perdita di pacchetti e byte rovinati. Serve alle prove sul PC."""

    def __init__(self, loss=0.0, corrupt=0.0, delay_s=0.002, air_max=eb.MAX_PACKET, bps=0.0, seed=1):
        self.loss, self.corrupt, self.delay, self.air_max, self.bps = loss, corrupt, delay_s, air_max, bps
        self.rng = random.Random(seed)
        self.a, self.b = self._End(self), self._End(self)
        self.a.peer, self.b.peer = self.b, self.a

    class _End:
        def __init__(self, link):
            self.link = link
            self.peer = None
            self.rx = queue.Queue()
            self.closed = False

        def write(self, data):
            lk = self.link
            for i in range(0, len(data), lk.air_max):
                pkt = bytearray(data[i:i + lk.air_max])
                if lk.bps:
                    time.sleep(len(pkt) * 10.0 / lk.bps)          # 10 bit per byte sulla seriale
                if lk.rng.random() < lk.loss:
                    continue
                if pkt and lk.rng.random() < lk.corrupt:
                    pkt[lk.rng.randrange(len(pkt))] ^= 0x5A
                self.peer.rx.put((time.monotonic() + lk.delay, bytes(pkt)))      # coda in ordine: la radio non scambia i pacchetti

        def read(self, n=256):
            try:
                ready, pkt = self.rx.get(timeout=0.05)
            except queue.Empty:
                return b""
            wait = ready - time.monotonic()
            if wait > 0:
                time.sleep(wait)
            return pkt

        def close(self):
            self.closed = True


class FakeConfigModule:
    """Modulo finto in modo configurazione (M2 M1 M0 = 1 1 1, 9600 8N1): risponde a C1 C1 C1 e accetta C0/C2 + 5 byte. Per le prove sul PC."""

    def __init__(self):
        self.cfg = eb.build_config()
        self._buf = bytearray()
        self._out = bytearray()

    def write(self, data):
        self._buf += data
        while True:
            if self._buf.startswith(eb.CMD_READ):
                self._out += self.cfg
                del self._buf[:3]
            elif self._buf.startswith(eb.CMD_VERSION):
                self._out += b"\xc3\x00\x00\x00"                      # formato inventato per le prove: quello vero va letto da un modulo vero
                del self._buf[:3]
            elif self._buf[:1] in (b"\xc0", b"\xc2") and len(self._buf) >= 6:
                eb.parse_config(bytes(self._buf[:6]))
                self.cfg = bytes(self._buf[:6])
                del self._buf[:6]
            else:
                break

    def read(self, n=256):
        time.sleep(0.01)
        out, self._out = bytes(self._out[:n]), self._out[n:]
        return out

    def close(self):
        pass


def read_config(stream, timeout=2.0):
    """Manda C1 C1 C1 (modulo in modo configurazione) e legge i 6 byte di risposta. Ritorna il dizionario dei parametri."""
    stream.write(eb.CMD_READ)
    got = b""
    t0 = time.monotonic()
    while len(got) < 6 and time.monotonic() - t0 < timeout:
        got += stream.read(6 - len(got))
    return eb.parse_config(got)


def write_config(stream, verify=True, **params):
    """Scrive i parametri (C0, salvati) e, con verify, li rilegge. Ritorna i parametri letti (o quelli scritti)."""
    cmd = eb.build_config(**params)
    stream.write(cmd)
    time.sleep(0.2)
    return read_config(stream) if verify else eb.parse_config(cmd)


def open_config_window(stream):
    """In trasmissione trasparente: E2 E2 E2 apre per 10 secondi la finestra in cui un comando C0 cambia i parametri; dopo 10 secondi il modulo lavora con i nuovi.
    (Dal manuale, pag. 11: non provato con un modulo vero.)"""
    stream.write(eb.WINDOW_E2)
    time.sleep(0.1)


def run_tx(stream, count, size, interval_s=0.0, stop=None, t0=None, now=time.monotonic):
    """Manda `count` frame di `size` byte. Ritorna (inviati, secondi)."""
    t_start = now()
    sent = 0
    for seq in range(count):
        if stop is not None and stop.is_set():
            break
        t_ms = int((now() - (t0 if t0 is not None else 0.0)) * 1000)
        stream.write(uf.encode_frame(make_payload(seq, count, size, t_ms)))
        sent += 1
        if interval_s > 0 and seq < count - 1:
            time.sleep(interval_s)
    return sent, now() - t_start


def run_rx(stream, count, window_s, stop=None, idle_s=None, t0=None, now=time.monotonic, hard_s=None):
    """Ascolta almeno `window_s` secondi; poi, se arrivano ancora dati, continua finche' non passano `idle_s` secondi senza dati (tetto `hard_s`, di base
    10 volte la finestra). Si ferma prima se sono arrivati `count` frame validi. Con i moduli veri la finestra fissa chiudeva troppo presto i frame lunghi
    (la seriale a 9600 baud porta circa 960 byte/s): 11/12/2026."""
    if hard_s is None:
        hard_s = window_s * 10 + 60
    dec = uf.Decoder()
    seen = {}
    bad_content = 0
    first = last = None
    lat = []
    t_start = now()
    last_data = None
    while True:
        el = now() - t_start
        flowing = idle_s is not None and last_data is not None and now() - last_data <= idle_s
        if not (el < window_s or (flowing and el < hard_s)):
            break
        if stop is not None and stop.is_set():
            break
        chunk = stream.read(256)
        if chunk:
            last_data = now()
        for p in dec.feed(chunk):
            r = check_payload(p)
            if r is None:
                bad_content += 1
                continue
            seq, total, t_ms = r
            if seq not in seen:
                seen[seq] = len(p)
                tn = now()
                first = first if first is not None else tn
                last = tn
                if t0 is not None:
                    lat.append(tn * 1000 - (t0 * 1000 + t_ms))
        if len(seen) >= count:
            break
        if idle_s is not None and last_data is not None and now() - last_data > idle_s:
            break
    return {"ok": len(seen), "bad_crc": dec.bad, "bad_content": bad_content, "bytes_ok": sum(seen.values()), "first": first, "last": last, "lat_ms": lat,
            "seqs": sorted(seen)}


def drain(stream, quiet_s=1.0, max_s=30.0, now=time.monotonic):
    """Legge e butta i byte in arrivo finche' per `quiet_s` secondi non arriva piu' nulla: i frame in ritardo di una prova non finiscono nella successiva."""
    t_start = last = now()
    while now() - t_start < max_s and now() - last < quiet_s:
        if stream.read(256):
            last = now()


def run_link_test(tx_stream, rx_stream, count, size, interval_s=0.0, wait_s=5.0, baud=9600):
    """Prova completa con i due moduli collegati a questo computer. Ritorna un dizionario di risultati.
    La finestra di ascolto parte dal tempo che la seriale (`baud`) impiega a portare tutti i frame, e si allunga finche' arrivano dati."""
    t0 = time.monotonic()
    stop = threading.Event()
    res = {}
    wire_len = len(uf.encode_frame(make_payload(0, count, size, 0)))
    window = count * (max(interval_s, 0.001) + wire_len * 10.0 / baud) + wait_s + count * 0.01
    th = threading.Thread(target=lambda: res.update(rx=run_rx(rx_stream, count, window, stop, idle_s=wait_s, t0=t0)), daemon=True)
    th.start()
    time.sleep(0.2)
    t_tx = time.monotonic()
    sent, dur = run_tx(tx_stream, count, size, interval_s, t0=t0)
    th.join(window * 10 + 70.0)
    drain(rx_stream, quiet_s=min(wait_s, 1.0))
    rx = res.get("rx") or {"ok": 0, "bad_crc": 0, "bad_content": 0, "bytes_ok": 0, "first": None, "last": None, "lat_ms": [], "seqs": []}
    span = (rx["last"] - t_tx) if rx["last"] else None
    wire = len(uf.encode_frame(make_payload(0, count, size, 0)))
    return {"sent": sent, "ok": rx["ok"], "bad_crc": rx["bad_crc"], "bad_content": rx["bad_content"], "loss_pct": 100.0 * (sent - rx["ok"]) / sent if sent else 0.0,
            "size": size, "wire_bytes": wire, "tx_s": dur, "span_s": span,
            "bps": (rx["bytes_ok"] * 8.0 / span) if span else 0.0,
            "lat_mean_ms": sum(rx["lat_ms"]) / len(rx["lat_ms"]) if rx["lat_ms"] else None, "lat_max_ms": max(rx["lat_ms"]) if rx["lat_ms"] else None}


def summary_line(r):
    lat = "" if r["lat_mean_ms"] is None else f" lat_medio={r['lat_mean_ms']:.0f}ms lat_max={r['lat_max_ms']:.0f}ms"
    return (f"UARTSUM inviati={r['sent']} ricevuti={r['ok']} crc_scartati={r['bad_crc']} perdita={r['loss_pct']:.1f}% "
            f"velocita={r['bps'] / 1000:.1f}kbit/s{lat}")


# ---------------------------------------------------------------------------------------------------------------------------------------------
# Prova a distanza: un modulo per computer. La stazione fissa fa da risponditore (rimanda ogni frame con i suoi contatori); la stazione mobile
# manda un frame alla volta e aspetta la risposta. Il tempo di andata e ritorno si misura con un solo orologio (nessuna sincronizzazione) e le
# perdite di andata e di ritorno si ricavano dai contatori che il risponditore mette nella risposta. Provata SOLO con moduli finti.
PING_MAGIC, ECHO_MAGIC = b"VP", b"VQ"
PING_HEADER = struct.Struct(">2sHHHIHH")      # magic, sessione, numero, totale, ms di invio, ricevuti dal risponditore, scartati dal risponditore
PING_MIN = PING_HEADER.size


def _fill(seq, n):
    return bytes((seq * 31 + i * 7) & 0xFF for i in range(n))


def make_ping(sid, seq, total, size, t_ms, magic=PING_MAGIC, rx_ok=0, rx_bad=0):
    """Frame di andata (VP) o di risposta (VQ) di `size` byte, con riempimento ricalcolabile."""
    size = max(size, PING_MIN)
    return PING_HEADER.pack(magic, sid & 0xFFFF, seq & 0xFFFF, total & 0xFFFF, t_ms & 0xFFFFFFFF, rx_ok & 0xFFFF, rx_bad & 0xFFFF) + _fill(seq & 0xFFFF, size - PING_MIN)


def check_ping(p):
    """Dizionario (kind 'ping' o 'echo', sid, seq, total, t_ms, rx_ok, rx_bad, size) se il payload e' valido, altrimenti None."""
    if len(p) < PING_MIN:
        return None
    magic, sid, seq, total, t_ms, rx_ok, rx_bad = PING_HEADER.unpack(p[:PING_MIN])
    if magic not in (PING_MAGIC, ECHO_MAGIC) or p[PING_MIN:] != _fill(seq, len(p) - PING_MIN):
        return None
    return {"kind": "ping" if magic == PING_MAGIC else "echo", "sid": sid, "seq": seq, "total": total, "t_ms": t_ms, "rx_ok": rx_ok, "rx_bad": rx_bad, "size": len(p)}


def run_echo(stream, stop=None, on_event=None, idle_s=None, now=time.monotonic):
    """Risponditore della stazione fissa: per ogni frame di andata valido rimanda subito un frame di risposta della stessa lunghezza, con quanti frame
    diversi della sessione ha ricevuto e quanti ne ha scartati per il CRC. Si ferma con `stop`, o dopo `idle_s` secondi senza dati se e' dato.
    Ritorna i contatori totali."""
    dec = uf.Decoder()
    st = {"pings": 0, "replied": 0, "sessions": 0, "bad_crc": 0, "foreign": 0}
    sid = None
    seen = set()
    bad0 = 0
    last_data = now()
    while True:
        if stop is not None and stop.is_set():
            break
        if idle_s is not None and now() - last_data > idle_s:
            break
        chunk = stream.read(256)
        if chunk:
            last_data = now()
        for p in dec.feed(chunk):
            r = check_ping(p)
            if r is None or r["kind"] != "ping":
                st["foreign"] += 1
                continue
            st["pings"] += 1
            if r["sid"] != sid:
                sid, seen, bad0 = r["sid"], set(), dec.bad
                st["sessions"] += 1
            seen.add(r["seq"])
            rx_ok, rx_bad = len(seen), dec.bad - bad0
            stream.write(uf.encode_frame(make_ping(r["sid"], r["seq"], r["total"], r["size"], r["t_ms"], ECHO_MAGIC, rx_ok, rx_bad)))
            st["replied"] += 1
            if on_event is not None:
                on_event({"sid": sid, "seq": r["seq"], "total": r["total"], "size": r["size"], "rx_ok": rx_ok, "rx_bad": rx_bad})
    st["bad_crc"] = dec.bad
    return st


def run_ping(stream, count, size, interval_s=0.0, timeout_s=5.0, stop=None, on_reply=None, sid=None, now=time.monotonic):
    """Stazione mobile: manda un frame alla volta e aspetta la risposta fino a `timeout_s`; poi passa al successivo dopo `interval_s`. `count` = 0: fino a
    `stop`. Una risposta tardiva (dopo il tempo massimo) conta lo stesso e porta il suo tempo vero. `on_reply(numero, rtt_ms o None, tardiva)` e' chiamata
    a ogni frame. Le perdite per direzione sono una STIMA dai contatori dell'ultima risposta (seq piu' alta ricevuta)."""
    sid = random.getrandbits(16) if sid is None else sid & 0xFFFF
    dec = uf.Decoder()
    pending = {}                 # numero (16 bit) -> (n, istante di invio)
    answered = {}                # n -> (rtt_ms, rx_ok, rx_bad)
    t_start = now()
    n = 0
    sent = 0
    while (count == 0 or n < count) and not (stop is not None and stop.is_set()):
        seq = n & 0xFFFF
        t_send = now()
        pending[seq] = (n, t_send)
        stream.write(uf.encode_frame(make_ping(sid, seq, count, size, int((t_send - t_start) * 1000))))
        sent += 1
        got_now = False
        deadline = t_send + timeout_s
        while now() < deadline and not (stop is not None and stop.is_set()):
            for p in dec.feed(stream.read(256)):
                r = check_ping(p)
                if r is None or r["kind"] != "echo" or r["sid"] != sid or r["seq"] not in pending:
                    continue
                k, ts = pending[r["seq"]]
                if k in answered:
                    continue
                rtt = (now() - ts) * 1000.0
                answered[k] = (rtt, r["rx_ok"], r["rx_bad"])
                late = k != n
                if on_reply is not None:
                    on_reply(k, rtt, late)
                if k == n:
                    got_now = True
            if got_now:
                break
        if not got_now and n not in answered and on_reply is not None and not (stop is not None and stop.is_set()):
            on_reply(n, None, False)
        n += 1
        if interval_s > 0 and (count == 0 or n < count):
            if stop is not None:
                stop.wait(interval_s)
            else:
                time.sleep(interval_s)
    # risposte che arrivano dopo l'ultimo frame
    t_end = now() + (min(timeout_s, 2.0) if sent else 0.0)
    while now() < t_end and len(answered) < sent and not (stop is not None and stop.is_set()):
        for p in dec.feed(stream.read(256)):
            r = check_ping(p)
            if r is not None and r["kind"] == "echo" and r["sid"] == sid and r["seq"] in pending and pending[r["seq"]][0] not in answered:
                k, ts = pending[r["seq"]]
                answered[k] = ((now() - ts) * 1000.0, r["rx_ok"], r["rx_bad"])
                if on_reply is not None:
                    on_reply(k, answered[k][0], True)
    rtts = [v[0] for v in answered.values()]
    res = {"sid": sid, "sent": sent, "replies": len(answered), "size": size, "wire_bytes": len(uf.encode_frame(make_ping(sid, 0, count, size, 0))),
           "bad_crc": dec.bad, "duration_s": now() - t_start,
           "loss_pct": 100.0 * (sent - len(answered)) / sent if sent else 0.0,
           "rtt_min_ms": min(rtts) if rtts else None, "rtt_mean_ms": sum(rtts) / len(rtts) if rtts else None, "rtt_max_ms": max(rtts) if rtts else None,
           "resp_ok": None, "resp_bad": None, "fwd_loss_pct": None, "ret_loss_pct": None}
    if answered:
        last = max(answered)
        _, a, b = answered[last]
        fwd = max(0, (last + 1) - a)
        ret = max(0, a - len([k for k in answered if k <= last]))
        res.update(resp_ok=a, resp_bad=b, fwd_loss_pct=100.0 * fwd / (last + 1), ret_loss_pct=(100.0 * ret / a) if a else 0.0)
    return res


def ping_summary_line(r):
    def f(v, fmt):
        return "?" if v is None else fmt % v
    return (f"UARTPING inviati={r['sent']} risposte={r['replies']} perdita_andata_ritorno={r['loss_pct']:.1f}% perdita_andata={f(r['fwd_loss_pct'], '%.1f')}% "
            f"perdita_ritorno={f(r['ret_loss_pct'], '%.1f')}% crc_scartati_qui={r['bad_crc']} crc_scartati_risponditore={f(r['resp_bad'], '%d')} "
            f"rtt_min={f(r['rtt_min_ms'], '%.0f')}ms rtt_medio={f(r['rtt_mean_ms'], '%.0f')}ms rtt_max={f(r['rtt_max_ms'], '%.0f')}ms")


DIST_COLUMNS = ["tempo", "punto", "distanza_km", "baud", "frame", "byte", "inviati", "risposte", "perdita_pct", "perdita_andata_pct", "perdita_ritorno_pct",
                "crc_scartati_qui", "crc_scartati_risponditore", "rtt_min_ms", "rtt_medio_ms", "rtt_max_ms", "note"]


def dist_row(r, punto="", km=None, baud="", note=""):
    """Riga di CSV di una misura a distanza (`run_ping`). I campi sconosciuti restano vuoti."""
    def v(x, nd=0):
        return "" if x is None else round(x, nd)
    return dict(tempo=datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"), punto=punto, distanza_km="" if km is None else round(km, 3), baud=baud, frame=r["sent"],
                byte=r["size"], inviati=r["sent"], risposte=r["replies"], perdita_pct=round(r["loss_pct"], 1), perdita_andata_pct=v(r["fwd_loss_pct"], 1),
                perdita_ritorno_pct=v(r["ret_loss_pct"], 1), crc_scartati_qui=r["bad_crc"], crc_scartati_risponditore=v(r["resp_bad"]), rtt_min_ms=v(r["rtt_min_ms"]),
                rtt_medio_ms=v(r["rtt_mean_ms"]), rtt_max_ms=v(r["rtt_max_ms"]), note=note)


def save_dist_csv(path, rows):
    """Aggiunge le righe al CSV (intestazione se il file e' nuovo); se esiste con un'altra intestazione rifiuta, per non mescolare colonne."""
    new = not os.path.exists(path) or os.path.getsize(path) == 0
    if not new:
        with open(path, encoding="utf-8") as f:
            if f.readline().strip().split(";") != DIST_COLUMNS:
                raise ValueError(f"{path} esiste con colonne diverse: scegli un altro nome")
    with open(path, "a", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=DIST_COLUMNS, delimiter=";")
        if new:
            w.writeheader()
        w.writerows(rows)
