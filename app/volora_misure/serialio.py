"""Schede: porta seriale vera (pyserial) e scheda finta per provare l'applicazione senza hardware."""
import math
import queue
import random
import threading
import time

from . import core


class BoardBase:
    """Interfaccia comune: righe in arrivo in `inbox` (per lo schermo) e attese di una riga con un prefisso (`expect`)."""

    def __init__(self, name):
        self.name = name
        self.inbox = queue.Queue()       # righe da mostrare: (direzione, testo) con direzione 'rx' | 'tx' | 'sys'
        self._watchers = []
        self.tap = None                  # facoltativa: funzione(direzione, testo) che riceve ogni riga (registro unico del banco di prova)
        self._lock = threading.Lock()
        self.chip = "SX1278"
        self.connected = False

    def _deliver(self, line):
        self.inbox.put(("rx", line))
        if self.tap:
            self.tap("rx", line)
        with self._lock:
            for w in list(self._watchers):
                w.put(line)

    def send(self, line):
        self.inbox.put(("tx", line))
        if self.tap:
            self.tap("tx", line)
        self._write(line)

    def expect(self, prefix, timeout):
        """Aspetta una riga che inizia con prefix (o ERR). Ritorna il testo o None allo scadere. Va chiamata PRIMA di mandare il comando."""
        q = queue.Queue()
        with self._lock:
            self._watchers.append(q)
        return _Waiter(self, q, prefix, timeout)

    def _drop(self, q):
        with self._lock:
            if q in self._watchers:
                self._watchers.remove(q)

    def close(self):
        pass


class _Waiter:
    def __init__(self, board, q, prefix, timeout):
        self.board, self.q, self.prefix, self.timeout = board, q, prefix, timeout

    def wait(self):
        end = time.time() + self.timeout
        try:
            while time.time() < end:
                try:
                    line = self.q.get(timeout=min(0.2, max(0.01, end - time.time())))
                except queue.Empty:
                    continue
                if line.startswith(self.prefix) or line.startswith("ERR"):
                    return line
            return None
        finally:
            self.board._drop(self.q)

    def cancel(self):
        self.board._drop(self.q)


class SerialBoard(BoardBase):
    def __init__(self, name, port, baud=921600):
        super().__init__(name)
        import serial  # noqa: pyserial
        self.ser = serial.Serial(port, baud, timeout=0.1)
        self.connected = True
        self._first_write = True
        self._stop = False
        self._thread = threading.Thread(target=self._read, daemon=True)
        self._thread.start()

    def _read(self):
        buf = b""
        while not self._stop:
            try:
                data = self.ser.read(256)
            except Exception as e:  # noqa
                self.inbox.put(("sys", f"porta chiusa: {e}"))
                self.connected = False
                return
            if not data:
                continue
            buf += data
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                text = raw.decode(errors="replace").strip()
                if text:
                    self._deliver(text)

    def _write(self, line):
        if self._first_write:
            # all'apertura la scheda si riavvia e sul filo possono arrivare byte spuri: una riga vuota li chiude, cosi' il primo comando arriva intero
            self._first_write = False
            self.ser.write(b"\n")
            time.sleep(0.05)
        self.ser.write((line + "\n").encode())

    def close(self):
        self._stop = True
        self.connected = False
        try:
            self.ser.close()
        except Exception:  # noqa
            pass


# ---------- Schede finte ----------
class FakeLink:
    """Collegamento finto fra due schede finte: la probabilita' di ricezione segue una curva attorno alla sensibilita' stimata del modo."""

    def __init__(self, att_db=0.0, seed=1):
        self.att_db = att_db
        self.rng = random.Random(seed)
        self.boards = []
        self.tx_done = False
        self.bench_done = False

    def other(self, board):
        for b in self.boards:
            if b is not board:
                return b
        return None


class FakeBoard(BoardBase):
    """Risponde come il firmware di misura (docs/firmware-misura.md): INFO, CALL, MODE, FREQ, POWER, PAYLOAD, TX, RX, CW, STOP."""

    def __init__(self, name, link, chip="SX1278", speed=1.0):
        super().__init__(name)
        self.link = link
        self.chip = chip
        self.connected = True
        self.speed = speed          # 1 = tempo reale, valori grandi = prove veloci
        self.call = ""
        self.mode_code = "L4"
        self.power = 2
        self.payload = 64
        self.freq = 433.475
        self._cmds = queue.Queue()
        self._rxing = False
        self._rx_pkts = []
        self._bench_pkts = []
        self.v3 = False                  # True: si comporta come il firmware V3 mobile (nominativo, modo voce/dati, potenza...) invece che come il firmware di misura
        self.v3_power, self.v3_freq, self.v3_gap, self.v3_gradino, self.v3_beacon = 17, 433.475, 0, None, False
        self.voice_mode = False
        self.bench_tune = (0.0, 0, 0)
        self.bench_agc = (6, 1)
        self._stop_flag = False
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()
        self._emit(f"misura 0.1.0 {chip}")

    def _emit(self, line):
        self._deliver(line)

    def _write(self, line):
        if line.strip().upper() in ("STOP", "X"):
            self._stop_flag = True
        self._cmds.put(line)

    def close(self):
        self.connected = False
        self._stop_flag = True
        self._cmds.put(None)

    def _run(self):
        while True:
            line = self._cmds.get()
            if line is None:
                return
            try:
                self._handle(line)
            except Exception as e:  # noqa
                self._emit(f"ERR interno {e}")

    def _v3_boot(self, why="riavvio da programma"):
        time.sleep(0.4 / self.speed)
        for ln in ("ets Jun  8 2016 00:22:57", "rst:0xc (SW_CPU_RESET),boot:0x13 (SPI_FAST_FLASH_BOOT)", "",
                   "VoLoRa V3 mobile con radio vera (STUDIO) SX1278, 433.475 MHz, 17 dBm", "radio pronta a R10",
                   f"[avvio] modo {'VOCE (voce V2, niente immagini)' if self.voice_mode else 'DATI (immagini, voce spenta)'}, heap libero 179220 byte",
                   f"nominativo: {self.call or '(non impostato: scrivi CALL IU5HJU)'}", f"ultimo riavvio: {why}"):
            self._emit(ln)
        time.sleep(0.2 / self.speed)
        self._emit("[gradino] R10 (LoRa)")

    def _handle_v3(self, t):
        """Comandi del firmware V3 mobile (finto): serve a provare la preparazione automatica delle schede. True se il comando e' gestito."""
        c = t[0].upper()
        if c == "STATO":
            if not self.call:
                self._emit("nessun nominativo (CALL xxx)")
            else:
                self._emit(f"{self.call} BLE scollegato, {self.v3_freq:.3f} MHz, gradino R10 (in ricerca), invio fermo, in RAM 0 byte, richieste 0 (ripetute 0), scartati 0, oggetti ricevuti 0, errori radio 0, coda persa 0")
                self._emit("gradino: " + ("libero" if self.v3_gradino is None else f"BLOCCATO a R{self.v3_gradino}"))
                self._emit(f"ciclo massimo 3 ms dall'ultimo STATO, pausa fra i frame di una raffica {self.v3_gap} ms, interrupt della radio 0")
            return True
        if c == "CALL" and len(t) >= 2:
            new = t[1].upper()
            changed = new != self.call
            self.call = new
            self._emit(f"OK nominativo {new}")
            if changed:
                self._emit(f'riavvio per annunciare il nome Bluetooth "VoLoRa-V3 {new}"...')
                self._v3_boot()
            return True
        if c == "MODO":
            if len(t) == 1:
                self._emit(f"modo {'VOCE' if self.voice_mode else 'DATI'} (MODO VOCE | MODO DATI: cambia e riavvia)")
            else:
                self.voice_mode = t[1].upper() == "VOCE"
                self._emit(f"[modo] passo al modo {'VOCE' if self.voice_mode else 'DATI'}: riavvio")
                self._v3_boot()
            return True
        if c == "POWER":
            if len(t) > 1:
                self.v3_power = int(t[1])
            self._emit(f"potenza normale {self.v3_power} dBm, in uso {self.v3_power} dBm (normale)")
            return True
        if c == "FREQ":
            if len(t) > 1:
                self.v3_freq = float(t[1].replace(",", "."))
                self._emit(f"OK frequenza {self.v3_freq:.3f} MHz salvata e applicata")
            else:
                self._emit(f"frequenza {self.v3_freq:.3f} MHz (campo del chip 137-175 e 410-525 MHz)")
            return True
        if c == "BEACON" and len(t) > 1:
            self.v3_beacon = t[1].upper() == "ON"
            self._emit(f"OK BEACON {'acceso' if self.v3_beacon else 'spento'} (uno ogni 30 s, con l'ora se l'orologio e' buono)")
            return True
        if c == "GAP":
            if len(t) > 1:
                self.v3_gap = int(t[1])
                self._emit(f"OK pausa fra i frame di una raffica: {self.v3_gap} ms (salvata)")
            else:
                self._emit(f"pausa fra i frame di una raffica: {self.v3_gap} ms. GAP <0-50> per cambiarla")
            return True
        if c == "GRADINO":
            if len(t) > 1 and t[1].upper() in ("AUTO", "OFF", "LIBERO"):
                self.v3_gradino = None
                self._emit("OK gradino libero: negoziazione normale")
            elif len(t) > 1:
                self.v3_gradino = int(t[1].upper().lstrip("R"))
                self._emit(f"OK gradino BLOCCATO a R{self.v3_gradino} (non salvato)")
            else:
                self._emit("gradino: libero (negoziazione normale)." if self.v3_gradino is None else f"gradino: BLOCCATO a R{self.v3_gradino}.")
            return True
        return False

    def _handle(self, line):
        t = line.split()
        if not t:
            return
        if self.v3 and self._handle_v3(t):
            return
        c = t[0].upper()
        if c == "INFO":
            self._emit(f"INFO misura 0.1.0 {self.chip} sync=0x5D tcxo=1.6")
        elif c in ("SHOW", "HELP"):
            self._emit(f"MODE {self.mode_code} | freq {self.freq} power {self.power} payload {self.payload} call {self.call or '-'}")
        elif c == "CALL" and len(t) == 2:
            self.call = t[1].upper()
            self._emit(f"OK call {self.call}")
        elif c == "MODE":
            code = _code_from_mode(t)
            if code is None:
                self._emit("ERR MODE non valido")
            else:
                self.mode_code = code
                self._emit(f"MODE {' '.join(t[1:])} | ready 1")
        elif c == "FREQ":
            self.freq = float(t[1]); self._emit(f"MODE freq {self.freq}")
        elif c == "POWER" and len(t) > 1:
            self.power = int(t[1]); self._emit(f"MODE power {self.power}")
        elif c == "PAYLOAD":
            self.payload = int(t[1]); self._emit(f"MODE payload {self.payload}")
        elif c == "TX" and len(t) >= 3:
            self._tx(int(t[1]), int(t[2]), int(t[3]) if len(t) > 3 else 1)
        elif c == "RX" and len(t) == 2:
            self._rx(int(t[1]))
        elif c == "CW":
            self._emit(f"CW start {t[1]} s"); time.sleep(0.2 / self.speed); self._emit("CW fine pacchetti=3")
        elif c in ("STOP", "X"):
            pass
        elif c == "MODO" and len(t) == 1:
            self._emit("modo VOCE (MODO VOCE | MODO DATI: cambia e riavvia)" if getattr(self, "voice_mode", False) else "modo DATI (MODO VOCE | MODO DATI: cambia e riavvia)")
        elif c == "POWER" and len(t) == 1:
            self._emit(f"potenza normale {self.power} dBm, in uso {self.power} dBm (normale)")
        elif c == "FSKTUNE":                         # firmware V3 mobile: banco di prova della radio (docs/prove-campo-lora-fsk.md)
            if len(t) >= 4:
                self.bench_tune = (float(t[1]), int(t[2]), int(t[3]))
                self._emit("OK FSK: filtro di ricezione %.1f kHz (0 = automatico), gaussiano %d (0 nessuno, 3/5/10 = BT 0,3/0,5/1,0), preambolo %d bit (non salvato)" %
                           (self.bench_tune[0], self.bench_tune[1], self.bench_tune[2] or 48))
            else:
                self._emit("FSK: filtro 0.0 kHz (0 automatico), gaussiano 0, preambolo 48 bit.")
        elif c == "FSKAGC":
            if len(t) >= 3:
                self.bench_agc = (int(t[1]), int(t[2]))
                self._emit("OK FSK: trigger AGC/AFC %d, AFC %s (non salvato)" % (self.bench_agc[0], "acceso" if self.bench_agc[1] else "spento"))
            else:
                self._emit("FSK: trigger AGC/AFC %d (0 nessuno, 1 interrupt RSSI, 6 preambolo, 7 entrambi), AFC acceso." % self.bench_agc[0])
        elif c == "FSKRX" and len(t) >= 3:
            self._bench_rx(int(t[1]), int(t[2]))
        elif c == "FSKTX" and len(t) >= 4:
            self._bench_tx(int(t[1]), int(t[2]), int(t[3]))
        elif c == "STATO":
            self._emit("%s BLE scollegato, 433.475 MHz, gradino R10 (in ricerca), invio fermo, in RAM 0 byte, richieste 0 (ripetute 0), scartati 0, oggetti ricevuti 0, errori radio 0, coda persa 0" % (self.call or "-"))
            self._emit("gradino: libero")
            self._emit("ciclo massimo 3 ms dall'ultimo STATO, pausa fra i frame di una raffica 0 ms, interrupt della radio 0")
        else:
            self._emit("ERR comando non riconosciuto (HELP)")

    # ----- banco di prova della radio del firmware V3 (finto): perdita per gradino e per impostazione -----
    def _bench_loss(self, rung, tx_tune, rx_tune, rx_agc):
        base = (0.45, 0.20, 0.10)[rung] if rung <= 2 else 0.01
        if rung == 0:
            bw = rx_tune[0]
            base *= 1.0 if not bw else (0.6 if bw <= 200 else 0.4)
        if tx_tune[1] in (3, 5, 10):
            base *= 0.7
        if tx_tune[2] >= 96:
            base *= 0.8
        if rx_agc == (1, 0):
            base = min(0.95, base * 1.1)
        return base

    def _bench_tx(self, rung, n, gap_ms):
        other = self.link.other(self)
        loss = self._bench_loss(rung, self.bench_tune, other.bench_tune if other else self.bench_tune, other.bench_agc if other else self.bench_agc)
        self._emit(f"[banco] mando {n} frame da 32 byte a R{rung} ({'LoRa' if rung > 2 else 'FSK'}), pausa {gap_ms} ms...")
        t0 = time.time()
        for i in range(n):
            if other is not None and self.link.rng.random() >= loss:
                other._bench_pkts.append((i, n))
            time.sleep(max(0.0, (gap_ms / 1000.0 + 0.003) / self.speed))
        self._emit(f"[banco] inviati {n} frame in {int((time.time() - t0) * 1000)} ms")
        self.link.bench_done = True

    def _bench_rx(self, rung, seconds):
        self._bench_pkts = []
        self.link.bench_done = False
        self._emit(f"[banco] ascolto a R{rung} ({'LoRa' if rung > 2 else 'FSK'}) per {seconds} s...")
        end = time.time() + max(2.0, seconds / self.speed)
        got, tot, first = set(), 0, None
        t0 = time.time()
        while time.time() < end:
            while self._bench_pkts:
                i, n = self._bench_pkts.pop(0)
                got.add(i); tot = n
                if first is None:
                    first = int((time.time() - t0) * 1000)
            time.sleep(0.01)
            if self.link.bench_done and not self._bench_pkts:
                break
        pct = int(100 * len(got) / tot) if tot else 0
        if got:                                                        # rapporto di qualita' come il firmware (valori del modello finto)
            snr = "%.1f" % (6.0 - 0.5 * (rung - 3)) if rung > 2 else "-"
            smin = "%.1f" % (4.0 - 0.5 * (rung - 3)) if rung > 2 else "-"
            self._emit(f"[banco] qualita' R{rung}: rssi_medio -41 rssi_min -44 snr_medio {snr} snr_min {smin} (su {len(got)} frame interi)")
        self._emit(f"[banco] R{rung}: ricevuti {len(got)} interi su {tot} attesi ({pct}%), corrotti 0, doppi 0, primo dopo {first or 0} ms")
        if tot:
            lost = [i for i in range(tot) if i not in got]
            self._emit("[banco] persi: " + " ".join(str(x) for x in lost[:60]) + (" ..." if len(lost) > 60 else "") + f" ({len(lost)})")
        self.link.bench_done = False

    def _tx(self, n, interval, start):
        other = self.link.other(self)
        sens = core.sens_estimate(self.mode_code)
        prx = self.power - self.link.att_db
        pok = 1.0 / (1.0 + math.exp(-(prx - sens) / 1.0))
        self._stop_flag = False
        ok = 0
        for i in range(n):
            if self._stop_flag:
                self._emit("STOP"); break
            seq = start + i
            self._emit(f"TX seq={seq} len={self.payload} toa_us=1000 calc_us=1000 st=0")
            if other is not None and self.link.rng.random() < pok:
                other._rx_pkts.append((seq, prx))
            ok += 1
            time.sleep(max(0.0, interval / 1000.0 / self.speed))
        self._emit(f"TXSUM sent={ok} toa_mean_us=1000 calc_us=1000")
        self.link.tx_done = True

    def _rx(self, seconds):
        self._rx_pkts = []
        self._stop_flag = False
        end = time.time() + max(3.0, seconds / self.speed)
        seen = []
        snr_sum = rssi_sum = 0.0
        while time.time() < end and not self._stop_flag:
            while self._rx_pkts:
                seq, prx = self._rx_pkts.pop(0)
                seen.append(seq)
                rssi_sum += prx; snr_sum += prx - (-174 + 10 * math.log10(125000) + 6)
                self._emit(f"RX seq={seq} len={self.payload} rssi={prx:.1f} snr={prx + 174 - 10 * math.log10(125000) - 6:.1f} fei=0 rs=0 status=0 bit_err=0")
            time.sleep(0.02)
            # chiusura anticipata quando il trasmettitore ha finito (la scheda finta lo sa)
            if getattr(self.link, "tx_done", False) and not self._rx_pkts:
                break
        n = len(seen)
        lost = (max(seen) - min(seen) + 1 - len(set(seen))) if seen else 0
        self._emit("RXSUM ok=%d bad=0 lost=%d dup=0 bit_err=0 first=%d last=%d rssi=%.1f snr=%.1f fei_hz=0" %
                   (n, lost, min(seen) if seen else 0, max(seen) if seen else 0, rssi_sum / n if n else float("nan"), snr_sum / n if n else float("nan")))
        self.link.tx_done = False


def _code_from_mode(t):
    """Codice del modo (L1.., F1..) da un comando MODE gia' diviso in parole; None se non e' uno dei modi dello studio."""
    from . import core as c
    try:
        if t[1].upper() == "LORA":
            bw, sf = float(t[2]), int(t[3])
            for i, (b, s) in enumerate(c.sm.LORA, 1):
                if abs(b - bw) < 0.01 and s == sf:
                    return f"L{i}"
        elif t[1].upper() == "FSK":
            br, dev = float(t[2]), float(t[3])
            for i, (b, d) in enumerate(c.sm.FSK, 1):
                if abs(b - br) < 0.01 and abs(d - dev) < 0.01:
                    return f"F{i}"
    except (IndexError, ValueError):
        pass
    return None


def fake_pair(speed=50.0, chip_a="SX1278", chip_b="SX1278", v3=False):
    link = FakeLink()
    a, b = FakeBoard("A", link, chip_a, speed), FakeBoard("B", link, chip_b, speed)
    a.v3 = b.v3 = v3
    link.boards = [a, b]
    return link, a, b
