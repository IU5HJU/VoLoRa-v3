"""Banco di prova della radio del firmware V3 mobile (FSK e LoRa) senza protocollo, automatizzato.

Usa i comandi seriali del firmware V3 (docs/prove-campo-lora-fsk.md): `FSKTUNE`, `FSKAGC`, `FSKRX <gradino> <secondi>` e `FSKTX <gradino> <quanti> <pausa ms>`.
Per ogni punto della prova una scheda ascolta e l'altra manda frame numerati da 32 byte con CRC16; chi ascolta dice quanti arrivano interi e quali si perdono.
Questo modulo non ha interfaccia grafica ne' seriale: lavora su schede che hanno `send()` e `expect()` (quelle vere e quelle finte di serialio.py).
Provato sul PC con le schede finte (tests/app/test_banco.py); mai con schede vere.
"""
import csv
import datetime
import math
import os
import queue
import re
import threading
import time

from . import core

pi = core.pi

RX_RE = re.compile(r"\[banco\] R(\d+): ricevuti (\d+) interi su (\d+) attesi \((\d+)%\), corrotti (\d+), doppi (\d+), primo dopo (\d+) ms")
LOST_RE = re.compile(r"\[banco\] persi:(.*?)\((\d+)\)\s*$")
TX_RE = re.compile(r"\[banco\] inviati (\d+) frame in (\d+) ms")

# Impostazioni radio da confrontare: (filtro di ricezione kHz, 0 = automatico; gaussiano 0/3/5/10; preambolo in bit, 0 = di base; trigger AGC/AFC; AFC)
PRESETS = {
    "base": dict(bw=0, shape=0, pre=0, trig=6, afc=1, desc="impostazioni di base del firmware (AGC dal preambolo, AFC acceso, preambolo 48 bit)"),
    "radiolib": dict(bw=0, shape=0, pre=0, trig=1, afc=0, desc="AGC/AFC come RadioLib (interrupt RSSI, AFC spento)"),
    "filtro200": dict(bw=200, shape=0, pre=0, trig=6, afc=1, desc="filtro di ricezione 200 kHz"),
    "filtro250": dict(bw=250, shape=0, pre=0, trig=6, afc=1, desc="filtro di ricezione 250 kHz"),
    "gauss05": dict(bw=0, shape=5, pre=0, trig=6, afc=1, desc="filtro gaussiano BT 0,5 in trasmissione"),
    "pre96": dict(bw=0, shape=0, pre=96, trig=6, afc=1, desc="preambolo da 96 bit (12 byte)"),
    "afc0": dict(bw=0, shape=0, pre=0, trig=6, afc=0, desc="AGC dal preambolo, AFC spento"),
}

COLUMNS = ["tempo", "tx", "rx", "gradino", "tipo", "frame", "pausa_ms", "impostazione", "inviati", "ricevuti", "attesi", "ricevuti_pct", "corrotti", "doppi",
           "primo_ms", "persi_n", "persi_max_di_fila", "schema_perdite", "persi"]


class BenchError(Exception):
    pass


def rung_kind(r):
    return "FSK" if r <= 2 else "LoRa"


def parse_rungs(text):
    """'0,1,2,4' o 'R0 R1 R2' -> [0, 1, 2]; ValueError se non sono gradini 0-14."""
    out = []
    for t in re.split(r"[,\s;]+", text.strip().upper()):
        if not t:
            continue
        if t.startswith("R"):
            t = t[1:]
        v = int(t)
        if not 0 <= v <= 14:
            raise ValueError(f"gradino {v} fuori da 0-14")
        if v not in out:
            out.append(v)
    if not out:
        raise ValueError("nessun gradino")
    return out


def parse_ints(text, lo, hi, what):
    out = []
    for t in re.split(r"[,\s;]+", text.strip()):
        if not t:
            continue
        v = int(t)
        if not lo <= v <= hi:
            raise ValueError(f"{what} {v} fuori da {lo}-{hi}")
        out.append(v)
    if not out:
        raise ValueError(f"nessun valore per {what}")
    return out


def frame_airtime_s(rung, nbytes=32):
    """Tempo in aria di un frame di prova (preambolo FSK da 6 byte, sincronia, lunghezza, CRC)."""
    if rung <= 2:
        br = (150.0, 100.0, 50.0)[rung]
        return (6 + 2 + 1 + nbytes + 2) * 8.0 / (br * 1000.0)
    return pi.frame_airtime_s(rung, nbytes)


def tx_seconds(rung, count, gap_ms):
    """Durata stimata della trasmissione: frame, pausa e un po' di sovraccarico del ciclo della scheda (2 ms a frame)."""
    return count * (frame_airtime_s(rung) + gap_ms / 1000.0 + 0.002)


def rx_window_s(rung, count, gap_ms):
    """Secondi di ascolto da chiedere a FSKRX: la trasmissione piu' i tempi di avvio (circa 2 s) e un margine."""
    return max(5, int(math.ceil(tx_seconds(rung, count, gap_ms) * 1.25 + 4.0)))


class Step:
    def __init__(self, rung, count, gap_ms, preset, tx_name, rx_name):
        self.rung, self.count, self.gap_ms, self.preset = rung, count, gap_ms, preset
        self.tx_name, self.rx_name = tx_name, rx_name

    def label(self):
        return f"{self.tx_name}->{self.rx_name} R{self.rung} {rung_kind(self.rung)} n={self.count} pausa={self.gap_ms} ms [{self.preset}]"


def build_plan(rungs, counts, gaps, presets, tx_name="A", rx_name="B", both_ways=False, repeats=1):
    """Elenco ordinato dei punti: per ogni verso, impostazione, gradino, numero di frame, pausa (e le ripetizioni)."""
    for p in presets:
        if p not in PRESETS:
            raise ValueError(f"impostazione sconosciuta: {p}")
    ways = [(tx_name, rx_name)] + ([(rx_name, tx_name)] if both_ways else [])
    steps = []
    for tx, rx in ways:
        for preset in presets:
            for r in rungs:
                for n in counts:
                    for g in gaps:
                        for _ in range(max(1, repeats)):
                            steps.append(Step(r, n, g, preset, tx, rx))
    return steps


def plan_seconds(steps):
    return sum(rx_window_s(s.rung, s.count, s.gap_ms) + 3 for s in steps)


# ------------------------------------------------------------------------------------------------------------ analisi
def parse_lost(text):
    """Numeri persi da '[banco] persi: 3 7 12 ... (57)': ritorna (elenco mostrato, totale dichiarato)."""
    m = LOST_RE.search(text)
    if not m:
        return [], 0
    nums = [int(x) for x in re.findall(r"\d+", m.group(1))]
    return nums, int(m.group(2))


def longest_run(lost):
    best = cur = 0
    prev = None
    for n in sorted(lost):
        cur = cur + 1 if prev is not None and n == prev + 1 else 1
        best = max(best, cur)
        prev = n
    return best


def loss_pattern(lost, total):
    """Descrizione breve di come si perdono i frame (per il registro): nessuna, isolate, a blocchi, periodica, o 'molte' se l'elenco e' troncato."""
    if total == 0:
        return "nessuna"
    shown = sorted(lost)
    if len(shown) < total:
        return "molte (elenco troncato)"
    if len(shown) < 3:
        return "poche"
    gaps = [b - a for a, b in zip(shown, shown[1:])]
    run = longest_run(shown)
    if run >= 3 and run * 3 >= len(shown):
        return f"a blocchi (fino a {run} di fila)"
    common = max(set(gaps), key=gaps.count)
    if common > 1 and gaps.count(common) >= 0.6 * len(gaps):
        return f"periodica (ogni {common})"
    if shown[0] == 0 and len(shown) >= 2 and shown[1] > 1:
        return "isolate (compreso il primo)"
    return "isolate"


# ------------------------------------------------------------------------------------------------------------ registro unico
class BenchLog:
    """Un solo file di registro con le righe delle due schede, i comandi e gli eventi del banco, ciascuna con l'ora."""

    def __init__(self, path=None, sink=None):
        self.path = path
        self.sink = sink                      # funzione(riga) per lo schermo
        self._lock = threading.Lock()
        self._f = open(path, "a", encoding="utf-8") if path else None
        self.lines = []

    def write(self, src, text):
        t = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S.%f")[:-3]
        line = f"{t} [{src}] {text}"
        with self._lock:
            self.lines.append(line)
            if self._f:
                self._f.write(line + "\n")
                self._f.flush()
        if self.sink:
            try:
                self.sink(line)
            except Exception:  # noqa
                pass

    def attach(self, board):
        """Fa copiare nel registro tutto quello che la scheda riceve e manda."""
        board.tap = lambda kind, text, name=board.name: self.write(name, ("> " if kind == "tx" else "") + text)

    def detach(self, board):
        board.tap = None

    def close(self):
        if self._f:
            self._f.close()
            self._f = None


# ------------------------------------------------------------------------------------------------------------ esecuzione
def _command(board, line, prefixes, timeout, log):
    """Manda un comando e aspetta una riga che inizia con uno dei prefissi; ritorna la riga o None. `comandi:` (comando sconosciuto) torna cosi' com'e'."""
    w = board.expect("", timeout)       # filtra sotto: ci interessano solo certe righe
    w.prefixes = prefixes
    board.send(line)
    return _wait_any(w, prefixes, timeout)


def _wait_any(w, prefixes, timeout, drop=True):
    """Aspetta nella coda del `expect` una riga con uno dei prefissi. `drop=False` lascia la coda attiva (per leggere altre righe dopo)."""
    end = time.time() + timeout
    try:
        while time.time() < end:
            try:
                line = w.q.get(timeout=min(0.2, max(0.01, end - time.time())))
            except queue.Empty:
                continue
            if any(line.startswith(p) for p in prefixes):
                return line
        return None
    finally:
        if drop:
            w.board._drop(w.q)


def apply_preset(board, preset, log, wait=4.0):
    p = PRESETS[preset]
    ok = True
    for cmd in (f"FSKTUNE {p['bw']} {p['shape']} {p['pre']}", f"FSKAGC {p['trig']} {p['afc']}"):
        r = _command(board, cmd, ("OK FSK", "ERR", "comandi:"), wait, log)
        if r is None:
            log.write("BANCO", f"{board.name}: nessuna risposta a '{cmd}'")
            ok = False
        elif r.startswith("ERR"):
            log.write("BANCO", f"{board.name}: {r}")
            ok = False
        elif r.startswith("comandi:"):
            log.write("BANCO", f"{board.name}: '{cmd.split()[0]}' non esiste su questa scheda (SX1262?): si continua senza")
    return ok


def run_step(tx, rx, step, log, stop=None):
    """Un punto: imposta le due schede, la ricevente ascolta, la trasmittente manda. Ritorna un dizionario con le colonne di COLUMNS."""
    log.write("BANCO", "---- " + step.label())
    for b in (tx, rx):
        apply_preset(b, step.preset, log)
    window = rx_window_s(step.rung, step.count, step.gap_ms)
    rx_w = rx.expect("", window + 20)
    tx_w = tx.expect("", window + 20)
    rx.send(f"FSKRX {step.rung} {window}")
    time.sleep(0.6)
    tx.send(f"FSKTX {step.rung} {step.count} {step.gap_ms}")
    txl = _wait_any(tx_w, ("[banco] inviati", "ERR"), window + 15)
    sent = 0
    if txl is None or txl.startswith("ERR"):
        log.write("BANCO", f"{tx.name}: la trasmissione non e' finita ({txl or 'nessuna risposta'})")
    else:
        m = TX_RE.search(txl)
        sent = int(m.group(1)) if m else 0
    # ricevente: la riga dell'esito e poi l'elenco dei persi (puo' mancare se non c'e' niente da elencare)
    rxl = _wait_any(rx_w, ("[banco] R", "ERR"), window + 15, drop=False)
    row = dict(tempo=datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"), tx=tx.name, rx=rx.name, gradino=step.rung, tipo=rung_kind(step.rung), frame=step.count,
               pausa_ms=step.gap_ms, impostazione=step.preset, inviati=sent, ricevuti=0, attesi=step.count, ricevuti_pct=0, corrotti=0, doppi=0, primo_ms="",
               persi_n=step.count, persi_max_di_fila=step.count, schema_perdite="", persi="")
    if rxl is None or rxl.startswith("ERR"):
        rx_w.board._drop(rx_w.q)
        log.write("BANCO", f"{rx.name}: nessun esito ({rxl or 'nessuna risposta'})")
        row["schema_perdite"] = "nessun esito"
        return row
    m = RX_RE.search(rxl)
    if not m:
        rx_w.board._drop(rx_w.q)
        log.write("BANCO", f"{rx.name}: riga dell'esito non riconosciuta: {rxl}")
        row["schema_perdite"] = "esito non riconosciuto"
        return row
    got, expected, pct, bad, dup, first = (int(m.group(i)) for i in (2, 3, 4, 5, 6, 7))
    lost, lost_total = [], 0
    if got < expected:
        extra = _wait_any(rx_w, ("[banco] persi:",), 4.0, drop=False)       # segue subito quella dell'esito
        if extra:
            lost, lost_total = parse_lost(extra)
    rx_w.board._drop(rx_w.q)
    total = lost_total or (expected - got)
    row.update(ricevuti=got, attesi=expected, ricevuti_pct=pct, corrotti=bad, doppi=dup, primo_ms=first, persi_n=total, persi_max_di_fila=longest_run(lost),
               schema_perdite=loss_pattern(lost, total), persi=" ".join(str(x) for x in lost))
    log.write("BANCO", f"esito: {got}/{expected} ({pct}%), persi {total}, schema: {row['schema_perdite']}")
    return row


def run_plan(tx_board, rx_board, steps, log, stop=None, progress=None, on_row=None, boards_by_name=None):
    """Esegue tutti i punti. `boards_by_name` serve se nel piano ci sono anche i versi opposti. Ritorna le righe."""
    by = boards_by_name or {tx_board.name: tx_board, rx_board.name: rx_board}
    rows = []
    for i, s in enumerate(steps):
        if stop is not None and stop.is_set():
            log.write("BANCO", "fermato dall'utente")
            break
        if progress:
            progress(i, len(steps), s)
        if stop is not None and stop.is_set():
            log.write("BANCO", "fermato dall'utente")
            break
        tx, rx = by[s.tx_name], by[s.rx_name]
        try:
            row = run_step(tx, rx, s, log, stop)
        except Exception as e:  # noqa
            log.write("BANCO", f"punto fallito: {e}")
            continue
        rows.append(row)
        if on_row:
            on_row(row)
    # a fine prova: lo stato delle due schede (pausa, gradino, interrupt della radio) nel registro
    for b in by.values():
        try:
            b.send("STATO")
        except Exception:  # noqa
            pass
    time.sleep(0.5)
    return rows


def save_csv(path, rows):
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=COLUMNS, delimiter=";")
        w.writeheader()
        for r in rows:
            w.writerow({k: r.get(k, "") for k in COLUMNS})


def default_log_path(folder=None):
    folder = folder or os.path.join(os.path.dirname(core.config_path()), "banco")
    os.makedirs(folder, exist_ok=True)
    return os.path.join(folder, "banco-" + datetime.datetime.now().strftime("%Y%m%d-%H%M%S") + ".log")
