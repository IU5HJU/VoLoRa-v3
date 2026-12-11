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
QUAL_RE = re.compile(r"\[banco\] qualita' R(\d+): rssi_medio (-?\d+) rssi_min (-?\d+) snr_medio (-?[\d.]+|-) snr_min (-?[\d.]+|-)")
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
    "combo": dict(bw=250, shape=5, pre=96, trig=6, afc=1, desc="filtro 250 kHz + gaussiano BT 0,5 + preambolo da 96 bit insieme"),
}

COLUMNS = ["tempo", "tx", "rx", "gradino", "tipo", "frame", "pausa_ms", "impostazione", "inviati", "ricevuti", "attesi", "ricevuti_pct", "corrotti", "doppi",
           "primo_ms", "persi_n", "persi_max_di_fila", "schema_perdite", "persi", "rssi_medio", "rssi_min", "snr_medio", "snr_min"]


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


def _command_re(board, line, pattern, timeout):
    """Come _command, ma aspetta una riga che corrisponde a un'espressione regolare (re.search); ERR conta sempre."""
    rx = re.compile(pattern)
    w = board.expect("", timeout)
    board.send(line)
    end = time.time() + timeout
    try:
        while time.time() < end:
            try:
                ln = w.q.get(timeout=min(0.2, max(0.01, end - time.time())))
            except queue.Empty:
                continue
            if ln.startswith("ERR") or rx.search(ln):
                return ln
        return None
    finally:
        board._drop(w.q)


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
    rxl = _wait_any(rx_w, ("[banco] qualita'", "[banco] R", "ERR"), window + 15, drop=False)
    qual = None
    if rxl and rxl.startswith("[banco] qualita'"):                 # il rapporto di qualita' del ricevente (firmware nuovo) precede la riga dell'esito
        qual = QUAL_RE.search(rxl)
        rxl = _wait_any(rx_w, ("[banco] R", "ERR"), 5.0, drop=False)
    row = dict(tempo=datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"), tx=tx.name, rx=rx.name, gradino=step.rung, tipo=rung_kind(step.rung), frame=step.count,
               pausa_ms=step.gap_ms, impostazione=step.preset, inviati=sent, ricevuti=0, attesi=step.count, ricevuti_pct=0, corrotti=0, doppi=0, primo_ms="",
               persi_n=step.count, persi_max_di_fila=step.count, schema_perdite="", persi="", rssi_medio="", rssi_min="", snr_medio="", snr_min="")
    if qual:
        row.update(rssi_medio=int(qual.group(2)), rssi_min=int(qual.group(3)), snr_medio="" if qual.group(4) == "-" else float(qual.group(4)), snr_min="" if qual.group(5) == "-" else float(qual.group(5)))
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
    log.write("BANCO", f"esito: {got}/{expected} ({pct}%), persi {total}, schema: {row['schema_perdite']}" + (f", RSSI {row['rssi_medio']} dBm (min {row['rssi_min']})" + (f", SNR {row['snr_medio']} dB (min {row['snr_min']})" if row['snr_medio'] != "" else "") if qual else ""))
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


# ------------------------------------------------------------------------------------------------------------ diagnosi di R0 in un solo comando
def build_diagnosis(tx_name="A", rx_name="B", quick=False):
    """Piano completo per capire perche' R0 perde frame: base e ripetizioni, pause fra i frame, ogni impostazione radio, il tutto nei due versi.
    quick: meta' dei frame, niente ripetizioni (circa 5 minuti invece di 15)."""
    n = 100 if quick else 200
    reps = 1 if quick else 2
    steps = []
    steps += build_plan([0, 1, 2, 4], [n], [0], ["base"], tx_name, rx_name, True, reps)                                   # A: base, ripetuto, nei due versi
    steps += build_plan([0, 1], [n], [3, 10, 30], ["base"], tx_name, rx_name, True, 1)                                   # B: la pausa fra i frame
    steps += build_plan([0, 1], [n], [0], ["radiolib", "afc0", "filtro200", "filtro250", "gauss05", "pre96", "combo"], tx_name, rx_name, True, 1)   # C: le impostazioni radio
    return steps


def preflight(boards, log, wait=4.0):
    """Prima della prova: chiede alle schede stato, modo e potenza (finiscono nel registro) e controlla che siano in modo Dati. Ritorna l'elenco dei problemi."""
    problems = []
    for b in boards:
        for cmd, pref in (("STATO", ("ciclo massimo", "nessun nominativo", "ERR")), ("MODO", ("modo ", "ERR", "comandi:")), ("POWER", ("potenza", "ERR", "comandi:"))):
            r = _command(b, cmd, pref, wait, log)
            if r is None:
                problems.append(f"{b.name}: nessuna risposta a {cmd} (e' il firmware V3 mobile a 115200 baud?)")
            elif cmd == "MODO" and "VOCE" in r.upper().split("(")[0]:
                problems.append(f"{b.name}: e' in modo VOCE: scrivi MODO DATI e aspetta il riavvio")
            elif r.startswith("comandi:") and cmd != "STATO":
                problems.append(f"{b.name}: il comando {cmd} non c'e' (firmware vecchio?)")
    return problems


def _mean(xs):
    xs = list(xs)
    return sum(xs) / len(xs) if xs else None


def _pct(row):
    return 100.0 * row["ricevuti"] / row["attesi"] if row.get("attesi") else 0.0


def summarize(rows):
    """Sommario leggibile dei risultati, con le conclusioni da trarre per R0 e R1 (regole semplici, soglia di 10 punti percentuali)."""
    out = []
    if not rows:
        return ["Nessun risultato."]

    def sel(**kw):
        return [r for r in rows if all(r.get(k) == v for k, v in kw.items())]

    def fmt(v):
        return "n.d." if v is None else f"{v:.0f}%"

    out.append("SOMMARIO DELLA DIAGNOSI (frame interi ricevuti, media dei punti)")
    out.append("")
    out.append("Gradini, impostazione base, pausa 0:")
    for g in sorted({r["gradino"] for r in rows}):
        base = sel(gradino=g, impostazione="base", pausa_ms=0)
        ab = [r for r in base if r["tx"] == base[0]["tx"]] if base else []
        ba = [r for r in base if r["tx"] != base[0]["tx"]] if base else []
        out.append(f"  R{g} {rung_kind(g)}: {fmt(_mean(_pct(r) for r in base))}  ({len(base)} prove; {base[0]['tx']}->{base[0]['rx']} {fmt(_mean(_pct(r) for r in ab))}"
                   f"{'; verso opposto ' + fmt(_mean(_pct(r) for r in ba)) if ba else ''})" if base else f"  R{g}: nessuna prova con la base")
    out.append("")
    notes = []
    for g in (0, 1):
        base0 = _mean(_pct(r) for r in sel(gradino=g, impostazione="base", pausa_ms=0))
        gaps = sorted({r["pausa_ms"] for r in rows if r["gradino"] == g and r["impostazione"] == "base"})
        if len(gaps) > 1 and base0 is not None:
            out.append(f"R{g}, effetto della pausa fra i frame:  " + "  ".join(f"{x} ms {fmt(_mean(_pct(r) for r in sel(gradino=g, impostazione='base', pausa_ms=x)))}" for x in gaps))
            best = max(((_mean(_pct(r) for r in sel(gradino=g, impostazione='base', pausa_ms=x)) or 0), x) for x in gaps)
            if best[0] - base0 >= 10:
                notes.append(f"R{g}: la pausa aiuta ({fmt(base0)} -> {fmt(best[0])} con {best[1]} ms): il ricevitore non fa in tempo a rimettersi in ascolto fra frame vicini. Azione: tenere una pausa fra i frame di una raffica ({best[1]} ms) o velocizzare il servizio della radio in ricezione.")
            elif base0 - best[0] >= 10:
                notes.append(f"R{g}: la pausa peggiora ({fmt(base0)} -> {fmt(best[0])}).")
            else:
                notes.append(f"R{g}: la pausa fra i frame non cambia niente (esclusa la mancanza di tempo del ricevitore).")
        out.append(f"R{g}, impostazioni radio (pausa 0):  " + "  ".join(f"{pr} {fmt(_mean(_pct(r) for r in sel(gradino=g, impostazione=pr, pausa_ms=0)))}" for pr in PRESETS if sel(gradino=g, impostazione=pr, pausa_ms=0)))
        for pr in PRESETS:
            if pr == "base":
                continue
            v = _mean(_pct(r) for r in sel(gradino=g, impostazione=pr, pausa_ms=0))
            if v is not None and base0 is not None and abs(v - base0) >= 10:
                notes.append(f"R{g}: '{pr}' {'migliora' if v > base0 else 'peggiora'} ({fmt(base0)} -> {fmt(v)}): {PRESETS[pr]['desc']}.")
        out.append("")
    # verso: una scheda che trasmette meglio dell'altra
    for g in (0, 1):
        base = sel(gradino=g, impostazione="base", pausa_ms=0)
        if base:
            names = sorted({r["tx"] for r in base})
            if len(names) == 2:
                m = {n: _mean(_pct(r) for r in base if r["tx"] == n) for n in names}
                if abs(m[names[0]] - m[names[1]]) >= 15:
                    notes.append(f"R{g}: i due versi sono diversi ({names[0]} trasmette {fmt(m[names[0]])}, {names[1]} {fmt(m[names[1]])}): guasto o differenza di una scheda (antenna, quarzo, esemplare), non del protocollo.")
    # schema delle perdite
    pat = {}
    for r in sel(gradino=0, impostazione="base", pausa_ms=0):
        k = r["schema_perdite"].split(" (")[0] or "?"
        pat[k] = pat.get(k, 0) + 1
    if pat:
        out.append("R0, schema delle perdite (base): " + ", ".join(f"{k} x{v}" for k, v in sorted(pat.items(), key=lambda x: -x[1])))
        out.append("")
    if any(r["corrotti"] for r in rows):
        notes.append(f"Frame corrotti ricevuti: {sum(r['corrotti'] for r in rows)} (CRC del frame sbagliato): errori di bit, non solo frame mancanti.")
    r0 = _mean(_pct(r) for r in sel(gradino=0, impostazione="base", pausa_ms=0))
    r4 = _mean(_pct(r) for r in sel(gradino=4, impostazione="base", pausa_ms=0))
    if r0 is not None and r0 >= 95:
        notes.insert(0, f"R0 regge senza correzioni ({fmt(r0)}).")
    elif r0 is not None and not any("migliora" in n or "aiuta" in n for n in notes):
        notes.append("Nessuna impostazione o pausa cambia R0 di 10 punti o piu': la causa e' altrove (sincronizzazione, sensibilita' al segnale forte, schede o antenne). Prossimo passo: ripetere con attenuatori da 10-20 dB fra le schede e confrontare.")
    if r4 is not None and r4 < 90:
        notes.append(f"Anche il LoRa R4 perde ({fmt(r4)}): il banco stesso o il collegamento non sono a posto, prima di giudicare R0.")
    out.append("CONCLUSIONI")
    out += ["  - " + n for n in notes] or ["  - (nessuna)"]
    return out


def run_diagnosis(by, tx_name, log, stop=None, quick=False, progress=None, on_row=None, summary_path=None, setup=None):
    """Un solo comando: controlli iniziali, tutto il piano della diagnosi nei due versi, STATO finale e sommario con le conclusioni.
    `by` = {'A': scheda, 'B': scheda}. Ritorna (righe, righe del sommario, problemi)."""
    rx_name = "B" if tx_name == "A" else "A"
    steps = build_diagnosis(tx_name, rx_name, quick)
    log.write("BANCO", f"DIAGNOSI R0 {'rapida' if quick else 'completa'}: {len(steps)} punti, circa {int(plan_seconds(steps) / 60)}-{int(plan_seconds(steps) / 60 * 1.5)} minuti")
    if setup:                                  # preparazione automatica delle schede (nominativi, modo, potenza, frequenza...)
        problems, _ = prepare_pair(by, setup["calls"], setup["power"], setup["freq"], log)
        if problems:
            for p in problems:
                log.write("BANCO", "PROBLEMA: " + p)
            return [], [], problems
    problems = preflight(list(by.values()), log)
    for p in problems:
        log.write("BANCO", "PROBLEMA: " + p)
    if problems:
        log.write("BANCO", "la diagnosi non parte: sistema i problemi sopra")
        return [], [], problems
    rows = run_plan(by[tx_name], by[rx_name], steps, log, stop, progress=progress, on_row=on_row, boards_by_name=by)
    summary = summarize(rows)
    for line in summary:
        log.write("SOMMARIO", line)
    if summary_path:
        with open(summary_path, "w", encoding="utf-8") as f:
            f.write("\n".join(summary) + "\n")
    return rows, summary, []


# ------------------------------------------------------------------------------------------------------------ preparazione automatica delle schede
FREQ_RE = re.compile(r"([0-9]+\.[0-9]+) MHz")
POWER_RE = re.compile(r"potenza normale (-?\d+) dBm")
GAP_RE = re.compile(r"pausa fra i frame di una raffica (\d+) ms")


def valid_call(c):
    c = c.strip().upper()
    return 3 <= len(c) <= 8 and c.isalnum()


def _wait_boot(board, w, log, timeout=40.0):
    """Aspetta la fine dell'avvio di una scheda (riga 'ultimo riavvio:', poi 1,5 s perche' parta il ciclo e la radio). `w` e' un expect creato PRIMA del comando."""
    r = _wait_any(w, ("ultimo riavvio:",), timeout)
    if r is None:
        log.write("BANCO", f"{board.name}: l'avvio non e' finito entro {int(timeout)} s")
        return False
    time.sleep(1.5)
    return True


def prepare_board(board, call, power, freq, log):
    """Porta una scheda con il firmware V3 mobile appena installato (senza nominativo) nello stato giusto per il banco: nominativo, modo DATI, potenza, frequenza dati, beacon spento, pausa 0,
    gradino libero, impostazioni FSK di base. Ritorna (problemi, informazioni)."""
    problems, info = [], {}
    n = board.name
    log.write("BANCO", f"--- preparo la scheda {n}: nominativo {call}, potenza {power} dBm, frequenza {freq:.3f} MHz")

    def stato():
        for k in range(4):
            r = _command_re(board, "STATO", r"^(nessun nominativo|\S+ BLE )", 4.0)
            if r is not None:
                return r
            time.sleep(1.5)
        return None

    r = stato()
    if r is None:
        return [f"{n}: nessuna risposta a STATO (porta giusta? firmware V3 mobile? velocita' 115200?)"], info
    first = r.split()[0] if r and not r.startswith("nessun") else ""
    if r.startswith("nessun nominativo") or first.upper() != call:
        w = board.expect("", 60)
        board.send(f"CALL {call}")
        if not _wait_boot(board, w, log):
            return [f"{n}: dopo CALL {call} la scheda non e' ripartita"], info
        r = stato()
        if r is None or r.startswith("nessun nominativo"):
            return [f"{n}: il nominativo non e' stato accettato"], info
    # modo DATI (solo i firmware con la voce hanno MODO)
    r = _command(board, "MODO", ("modo ", "ERR", "comandi:"), 4.0, log)
    if r is not None and r.startswith("modo ") and "VOCE" in r.split("(")[0].upper():
        w = board.expect("", 60)
        board.send("MODO DATI")
        if not _wait_boot(board, w, log):
            return [f"{n}: dopo MODO DATI la scheda non e' ripartita"], info
        r = _command(board, "MODO", ("modo ", "ERR", "comandi:"), 4.0, log)
    info["modo"] = "DATI" if (r is None or r.startswith("comandi:") or "DATI" in r.upper()) else "VOCE"
    if info["modo"] != "DATI":
        problems.append(f"{n}: resta in modo VOCE")
    # potenza
    r = _command(board, "POWER", ("potenza normale", "ERR"), 4.0, log)
    m = POWER_RE.search(r or "")
    if not m or int(m.group(1)) != power:
        r = _command(board, f"POWER {power}", ("potenza normale", "ERR"), 4.0, log)
        m = POWER_RE.search(r or "")
    info["potenza"] = int(m.group(1)) if m else None
    if info["potenza"] != power:
        problems.append(f"{n}: potenza {info['potenza']} dBm invece di {power}")
    # frequenza dati
    r = _command(board, "FREQ", ("frequenza", "ERR"), 4.0, log)
    m = FREQ_RE.search(r or "")
    if not m or abs(float(m.group(1)) - freq) > 0.0005:
        r = _command(board, f"FREQ {freq:.3f}", ("OK", "ERR", "frequenza"), 6.0, log)
        r = _command(board, "FREQ", ("frequenza", "ERR"), 4.0, log)
        m = FREQ_RE.search(r or "")
    info["freq"] = float(m.group(1)) if m else None
    if info["freq"] is None or abs(info["freq"] - freq) > 0.0005:
        problems.append(f"{n}: frequenza {info['freq']} MHz invece di {freq:.3f}")
    # il resto: valori sicuri
    for cmd, pref in (("BEACON OFF", ("OK BEACON", "ERR")), ("GAP 0", ("OK pausa", "ERR")), ("GRADINO AUTO", ("OK gradino", "ERR")), ("FSKTUNE 0 0 0", ("OK FSK", "ERR", "comandi:")),
                      ("FSKAGC 6 1", ("OK FSK", "ERR", "comandi:"))):
        r = _command(board, cmd, pref, 4.0, log)
        if r is None or r.startswith("ERR"):
            problems.append(f"{n}: {cmd}: {r or 'nessuna risposta'}")
    # controllo finale
    r = stato()
    m = GAP_RE.search((r or "") + " ")
    info["call"] = (r.split()[0].upper() if r and not r.startswith("nessun") else "")
    if info["call"] != call:
        problems.append(f"{n}: nominativo {info['call'] or 'assente'} invece di {call}")
    log.write("BANCO", f"scheda {n}: pronta" if not problems else f"scheda {n}: PROBLEMI: " + "; ".join(problems))
    return problems, info


def prepare_pair(by, calls, power, freq, log):
    """Prepara le due schede una dopo l'altra e controlla che siano coerenti (nominativi diversi, stessa frequenza e potenza, tutte e due in modo DATI)."""
    problems = []
    for name in ("A", "B"):
        c = calls.get(name, "").strip().upper()
        if not valid_call(c):
            problems.append(f"{name}: nominativo non valido ('{c}'): da 3 a 8 lettere o cifre")
    if calls.get("A", "").strip().upper() == calls.get("B", "").strip().upper() and not problems:
        problems.append("i due nominativi sono uguali: ogni scheda ne vuole uno suo")
    if problems:
        return problems, {}
    infos = {}
    for name in ("A", "B"):
        p, info = prepare_board(by[name], calls[name].strip().upper(), power, freq, log)
        problems += p
        infos[name] = info
    if not problems:
        a, b = infos["A"], infos["B"]
        if a.get("freq") != b.get("freq") or a.get("potenza") != b.get("potenza"):
            problems.append("le due schede non hanno la stessa frequenza o potenza")
    log.write("BANCO", "le due schede sono pronte per la prova" if not problems else "PREPARAZIONE FALLITA: " + "; ".join(problems))
    return problems, infos
