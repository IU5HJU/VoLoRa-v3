#!/usr/bin/env python3
"""Programma per questo computer: configura i moduli Ebyte E28-2G4T27SX e mostra lo spettro 2400-2500 MHz con i canali Wi-Fi.
Rifa' le operazioni fatte il 12/12/2026 (docs/e28-riferimento.md): leggere i moduli, scrivere la configurazione (frequenza in MHz, di base quella di progetto
2430 MHz / 2M / 115200 / 17 dBm), misurare l'RSSI del canale (modo 1), provare il collegamento A->B (modo 0). Serve pyserial e tkinter.

Cosa mostra lo spettro (e cosa NO):
- barra «Wi-Fi visto da questo PC»: segnale delle reti Wi-Fi che il PC riceve (NetworkManager, qualita' 0-100, NON dBm). Non e' una misura del modulo;
- riga dei canali Wi-Fi 1-13 (2412-2472 MHz, larghezza nominale 20 MHz, standard) con il numero di reti per canale;
- riga del modulo: banda dei radioamatori 2400-2450 MHz, griglia del modulo alla velocita' d'aria scelta, canale scelto (larghezza disegnata = PASSO fra i
  canali, dato del manuale: la larghezza di banda occupata dal segnale NON e' nota) e le misure RSSI del modulo (mediana del byte grezzo, NON in dBm).
Il modulo non ha uno spettro: l'RSSI si legge un canale alla volta (modo 1), quindi i punti si aggiungono uno per volta.
Provato sul PC con moduli finti (tests/app/test_e28_config.py); con moduli veri valgono le prove di docs/e28-riferimento.md, NON questo programma.

Avvio: python3 tools/e28_config.py"""
import os
import queue
import sys
import threading
import time
import datetime

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "app"))
import ebyte_e28 as eb  # noqa: E402
import e28_spettro as sp  # noqa: E402
from volora_misure import uartlink as ul  # noqa: E402

REPO_MEASURES = os.path.join(HERE, "..", "docs", "misure", "rssi-2026-12-12.csv")
USER_MEASURES = os.path.join(os.path.expanduser("~"), "e28_rssi.csv")
# Livelli M2 M1 M0 di ogni modo (manuale). Sulla scheda di prova usata il 12/12/2026 ponticello APERTO = 1, CHIUSO = 0 (provato su moduli veri).
JUMPERS = {3: (1, 1, 1), 0: (1, 0, 0), 1: (1, 0, 1)}
MODE_NAME = {3: "modo 3 · configurazione", 0: "modo 0 · trasmissione", 1: "modo 1 · RSSI"}
MODE_FOR = {3: "per Leggi e Scrivi", 0: "uso normale e Prova A→B", 1: "per Misura RSSI"}


def jumper_text(mode):
    """Es. «M2 APERTO · M1 CHIUSO · M0 CHIUSO» (aperto = 1, chiuso = 0 sulla scheda di prova)."""
    return " · ".join(f"{n} {'APERTO' if lv else 'CHIUSO'}" for n, lv in zip(("M2", "M1", "M0"), JUMPERS[mode]))


def mode_text(mode):
    return f"{MODE_NAME[mode].upper()} (M2 M1 M0 = {' '.join(map(str, JUMPERS[mode]))}):\n{jumper_text(mode)}"


AIR_CHOICES = {eb.AIR_NAMES[c]: c for c in range(1, 8)}
POWERS = ("27", "23", "20", "17")
REF = eb.REFERENCE


def chan_for_mhz(mhz, code, baud):
    """(CHAN, errore): il canale che da' esattamente `mhz` a questa velocita' d'aria, nella banda 2400-2450 MHz."""
    if not sp.HAM_LO <= mhz <= sp.HAM_HI:
        return None, f"{mhz:g} MHz e' fuori dalla banda di lavoro 2400-2450 MHz"
    step = eb.channel_step_mhz(code, baud)
    chan = round((mhz - 2400) / step)
    if abs(2400 + chan * step - mhz) > 1e-6:
        return None, f"a {eb.AIR_NAMES[code]} la griglia e' di {step:g} MHz: {mhz:g} MHz non c'e' (vicine: {', '.join(f'{x:g}' for x in sp.grid_mhz(code, baud) if abs(x - mhz) <= step)} MHz)"
    return chan, None


def port_access(port, stat=os.stat, access=os.access, groups=os.getgroups):
    """(stato, spiegazione) dei permessi di una porta seriale. stato: 'ok', 'assente', 'attesa' (ancora root:root dopo la riaccensione), 'gruppo' (manca il gruppo)."""
    try:
        st = stat(port)
    except OSError:
        return "assente", f"{port} non c'è: scheda scollegata o in riaccensione"
    if access(port, os.R_OK | os.W_OK):
        return "ok", f"{port} accessibile"
    try:
        import grp
        gname = grp.getgrgid(st.st_gid).gr_name
    except (ImportError, KeyError):
        gname = str(st.st_gid)
    if st.st_gid == 0:
        return "attesa", f"{port} è ancora root:root (dopo ogni riaccensione dura 10-20 s): il programma aspetta da solo"
    if st.st_gid not in groups():
        return "gruppo", f"{port} è del gruppo {gname} e il tuo utente non ne fa parte: esegui «sudo usermod -aG {gname} $USER» e riaccedi alla sessione"
    return "altro", f"{port}: permessi insufficienti (gruppo {gname}, modo {oct(st.st_mode & 0o777)})"


def open_wait(opener, port, baud, parity, log, timeout=60.0, pause=1.0):
    """Apre la porta; dopo ogni riaccensione /dev/ttyUSB* resta qualche secondo non accessibile (root:root): si riprova fino a `timeout`."""
    t0, told = time.monotonic(), False
    while True:
        try:
            return opener(port, baud, parity)
        except OSError as e:
            if time.monotonic() - t0 > timeout:
                raise
            if not told:
                log(f"aspetto che la porta {port} sia accessibile: {port_access(port)[1]}")
                told = True
            time.sleep(pause)


def list_ports():
    try:
        from serial.tools import list_ports as lp
        return sorted(p.device for p in lp.comports() if p.device.startswith(("/dev/ttyUSB", "/dev/ttyACM", "COM")))
    except Exception:  # noqa: BLE001
        import glob
        return sorted(glob.glob("/dev/ttyUSB*") + glob.glob("/dev/ttyACM*"))


class App:
    def __init__(self, root, opener=None, scan=None, ask=None, user_measures=None, ports=None, wait_timeout=60.0):
        import tkinter as tk
        from tkinter import ttk, messagebox
        self.tk, self.ttk = tk, ttk
        self.root = root
        self.opener = opener or (lambda port, baud, parity: ul.SerialStream(port, baud, parity))
        self.scan = scan or sp.wifi_scan
        self.ask = ask or (lambda msg: messagebox.askokcancel("Cambio di modo", msg))
        self.user_measures = user_measures or USER_MEASURES
        self.wait_timeout = wait_timeout
        self.q = queue.Queue()
        self.busy = False
        self.nets, self.wifi_err = [], None
        self.mod_freq = {}                                       # porta -> (MHz, passo) letto o scritto sul modulo
        self.measures = sp.load_measures(REPO_MEASURES) + sp.load_measures(self.user_measures)
        root.title("Moduli E28 a 2,4 GHz: configurazione e spettro")
        v = self.v = {}
        ports = ports if ports is not None else list_ports()
        for k, d in (("a", ports[0] if ports else ""), ("b", ports[1] if len(ports) > 1 else ""), ("mhz", f"{REF['mhz']:g}"),
                     ("air", eb.AIR_NAMES[REF["air_code"]]), ("baud", str(REF["baud"])), ("pot", str(REF["power_dbm"])),
                     ("secs", "30"), ("frames", "50"), ("size", "100"), ("pause", "0.1"), ("skip", "0")):
            v[k] = tk.StringVar(value=d)
        top = ttk.LabelFrame(root, text="Moduli (porte seriali)")
        top.pack(fill="x", padx=6, pady=3)
        for i, (k, lab) in enumerate((("a", "Modulo A"), ("b", "Modulo B (facoltativo)"))):
            ttk.Label(top, text=lab).grid(row=0, column=2 * i, padx=4)
            cb = ttk.Combobox(top, textvariable=v[k], values=ports, width=16)
            cb.grid(row=0, column=2 * i + 1, padx=4)
            setattr(self, "cb_" + k, cb)
        ttk.Button(top, text="Aggiorna porte", command=self.refresh_ports).grid(row=0, column=4, padx=6)
        ttk.Checkbutton(top, text="non chiedere i ponticelli", variable=v["skip"], onvalue="1", offvalue="0").grid(row=0, column=5, padx=6)
        ttk.Button(top, text="Controlla permessi", command=self.check_ports).grid(row=0, column=6, padx=6)
        self.lbl_perm = ttk.Label(top, text="")
        self.lbl_perm.grid(row=1, column=0, columnspan=7, sticky="w", padx=4)
        jp = ttk.LabelFrame(root, text="Ponticelli del modulo (scheda di prova: APERTO = 1, CHIUSO = 0) — il riquadro giallo è il modo richiesto adesso")
        jp.pack(fill="x", padx=6, pady=3)
        self.need_mode = None
        self.jv = tk.Canvas(jp, width=1080, height=96, bg="white", highlightthickness=0)
        self.jv.pack(padx=4, pady=2)
        cfg = ttk.LabelFrame(root, text="Configurazione (si scrive una volta in modo 3, poi il modulo resta in modo 0)")
        cfg.pack(fill="x", padx=6, pady=3)
        ttk.Label(cfg, text="Velocità d'aria").grid(row=0, column=0, padx=4)
        self.cb_air = ttk.Combobox(cfg, textvariable=v["air"], values=list(AIR_CHOICES), width=12, state="readonly")
        self.cb_air.grid(row=0, column=1)
        ttk.Label(cfg, text="Seriale (baud)").grid(row=0, column=2, padx=4)
        ttk.Combobox(cfg, textvariable=v["baud"], values=[str(b) for b in eb.BAUDS], width=8, state="readonly").grid(row=0, column=3)
        ttk.Label(cfg, text="Frequenza (MHz)").grid(row=0, column=4, padx=4)
        self.cb_mhz = ttk.Combobox(cfg, textvariable=v["mhz"], width=8)
        self.cb_mhz.grid(row=0, column=5)
        ttk.Label(cfg, text="Potenza (dBm)").grid(row=0, column=6, padx=4)
        ttk.Combobox(cfg, textvariable=v["pot"], values=POWERS, width=4, state="readonly").grid(row=0, column=7)
        self.lbl_chan = ttk.Label(cfg, text="")
        self.lbl_chan.grid(row=1, column=0, columnspan=8, sticky="w", padx=4)
        self.btn = {}
        bar = ttk.Frame(root)
        bar.pack(fill="x", padx=6, pady=3)
        for name, txt, cmd in (("ref", "Valori di progetto (2430 MHz)", self.set_reference), ("leggi", "Leggi i moduli (modo 3)", self.do_leggi),
                               ("scrivi", "Scrivi i moduli (modo 3)", self.do_scrivi), ("rssi", "Misura RSSI del canale (modo 1)", self.do_rssi),
                               ("prova", "Prova A→B (modo 0)", self.do_prova), ("wifi", "Aggiorna Wi-Fi", self.do_wifi)):
            b = ttk.Button(bar, text=txt, command=cmd)
            b.pack(side="left", padx=3)
            self.btn[name] = b
        par = ttk.Frame(root)
        par.pack(fill="x", padx=6)
        for lab, k, w in (("RSSI: secondi", "secs", 4), ("Prova: frame", "frames", 5), ("byte", "size", 5), ("pausa s", "pause", 5)):
            ttk.Label(par, text=lab).pack(side="left", padx=3)
            ttk.Entry(par, textvariable=v[k], width=w).pack(side="left")
        self.W, self.L = 900, 140
        self.cv = tk.Canvas(root, width=self.L + self.W + 40, height=380, bg="white", highlightthickness=1)
        self.cv.pack(padx=6, pady=4)
        self.txt = tk.Text(root, height=12, width=130)
        self.txt.pack(fill="both", expand=True, padx=6, pady=3)
        self.cb_air.bind("<<ComboboxSelected>>", lambda e: self.on_change())
        for k in ("mhz", "baud"):
            v[k].trace_add("write", lambda *a: self.on_change())
        self.on_change()
        self.draw_jumpers()
        self.check_ports()
        self.pump()
        self.log("Programma pronto. Valori di base = decisione di progetto 12/12/2026 (docs/e28-riferimento.md). Lo spettro Wi-Fi è quello visto da questo PC.")

    # ---- utilità --------------------------------------------------------------------------------------------------------------------
    def log(self, s):
        self.q.put(("log", s))

    def pump(self):
        self.flush()
        self.root.after(100, self.pump)

    def flush(self):
        """Porta sullo schermo i messaggi dei lavori in corso (si fa dal filo principale)."""
        try:
            while True:
                k, *a = self.q.get_nowait()
                if k == "log":
                    self.txt.insert("end", a[0] + "\n")
                    self.txt.see("end")
                elif k == "draw":
                    self.draw()
                elif k == "idle":
                    self.busy = False
                    for b in self.btn.values():
                        b.state(["!disabled"])
        except queue.Empty:
            pass

    def wait_idle(self, timeout=60.0):
        """Per le prove: fa girare l'interfaccia finche' il lavoro in corso e' finito."""
        t0 = time.monotonic()
        while self.busy and time.monotonic() - t0 < timeout:
            self.root.update()
            time.sleep(0.02)
        self.root.update()
        self.flush()

    def start(self, name, mode, fn):
        if self.busy:
            return False
        if mode is not None and self.v["skip"].get() != "1":
            if not self.ask(f"{name}\n\nMetti TUTTI i moduli in {mode_text(mode)}\n\nQuando hai finito premi OK."):
                return False
        self.need_mode = mode
        self.draw_jumpers()
        self.busy = True
        for b in self.btn.values():
            b.state(["disabled"])

        def work():
            try:
                fn()
            except Exception as e:      # noqa: BLE001
                self.log(f"ERR {name}: {e.__class__.__name__}: {e}")
            finally:
                self.q.put(("draw",))
                self.q.put(("idle",))
        threading.Thread(target=work, daemon=True).start()
        return True

    def ports_ab(self, need_both=False):
        ports = [p for p in (self.v["a"].get().strip(), self.v["b"].get().strip()) if p]
        if need_both and len(ports) < 2:
            raise ValueError("servono due porte (modulo A e modulo B)")
        if not ports:
            raise ValueError("scegli almeno la porta del modulo A")
        return ports

    def params(self):
        code, baud = AIR_CHOICES[self.v["air"].get()], int(self.v["baud"].get())
        try:
            mhz = float(self.v["mhz"].get().replace(",", "."))
        except ValueError:
            raise ValueError("la frequenza deve essere un numero in MHz") from None
        chan, err = chan_for_mhz(mhz, code, baud)
        if err:
            raise ValueError(err)
        return dict(addr=0, parity="8N1", baud=baud, air_code=code, chan=chan, fixed=False, lbt=False, power_dbm=int(self.v["pot"].get())), mhz

    def refresh_ports(self):
        p = list_ports()
        self.cb_a["values"] = self.cb_b["values"] = p
        self.log("porte: " + (", ".join(p) or "nessuna"))
        self.check_ports()

    def check_ports(self):
        """Mostra se le porte scelte sono accessibili (permessi dell'utente sulla seriale)."""
        msgs = []
        for k in ("a", "b"):
            port = self.v[k].get().strip()
            if port:
                st, m = port_access(port)
                msgs.append(("✔ " if st == "ok" else "⚠ ") + m)
        self.lbl_perm.config(text="   |   ".join(msgs) or "⚠ nessuna porta scelta")
        for m in msgs:
            self.log("permessi: " + m)
        return msgs

    def draw_jumpers(self):
        c = self.jv
        c.delete("all")
        for i, mode in enumerate((3, 0, 1)):
            x0 = 8 + i * 345
            hot = mode == self.need_mode
            c.create_rectangle(x0, 4, x0 + 335, 92, outline="#e6b800" if hot else "#bbb", width=4 if hot else 1, fill="#fff8d6" if hot else "white")
            c.create_text(x0 + 8, 16, anchor="w", text=MODE_NAME[mode].upper() + f"   (M2 M1 M0 = {' '.join(map(str, JUMPERS[mode]))})", font=("TkDefaultFont", 9, "bold"))
            for j, (name, lv) in enumerate(zip(("M2", "M1", "M0"), JUMPERS[mode])):
                bx = x0 + 10 + j * 105
                c.create_rectangle(bx, 30, bx + 95, 62, fill="white" if lv else "#333", outline="black", width=2, dash=(4, 3) if lv else ())
                c.create_text(bx + 47, 46, text=f"{name} {'APERTO' if lv else 'CHIUSO'}", fill="black" if lv else "white", font=("TkDefaultFont", 9, "bold"))
            c.create_text(x0 + 8, 78, anchor="w", text=MODE_FOR[mode], fill="#444")

    def on_change(self):
        try:
            code, baud = AIR_CHOICES[self.v["air"].get()], int(self.v["baud"].get())
            self.cb_mhz["values"] = [f"{x:g}" for x in sp.grid_mhz(code, baud)]
            _, mhz = self.params()
            self.lbl_chan.config(text=f"CHAN {chan_for_mhz(mhz, code, baud)[0]} = {mhz:g} MHz; passo del canale {eb.channel_step_mhz(code, baud):g} MHz; "
                                      f"griglia: {', '.join(f'{x:g}' for x in sp.grid_mhz(code, baud))} MHz")
        except (ValueError, KeyError) as e:
            self.lbl_chan.config(text=f"⚠ {e}")
        self.draw()

    def set_reference(self):
        self.v["air"].set(eb.AIR_NAMES[REF["air_code"]])
        self.v["baud"].set(str(REF["baud"]))
        self.v["mhz"].set(f"{REF['mhz']:g}")
        self.v["pot"].set(str(REF["power_dbm"]))

    # ---- operazioni -------------------------------------------------------------------------------------------------------------------
    def do_leggi(self):
        try:
            ports = self.ports_ab()
        except ValueError as e:
            return self.log(f"ERR {e}")
        self.start("Leggi i moduli", 3, lambda: self._leggi(ports))

    def _leggi(self, ports):
        ref = eb.build_config(addr=0, parity=REF["parity"], baud=REF["baud"], air_code=REF["air_code"], chan=chan_for_mhz(REF["mhz"], REF["air_code"], REF["baud"])[0],
                              power_dbm=REF["power_dbm"])
        for p in ports:
            s = open_wait(self.opener, p, 9600, "N", self.log, self.wait_timeout)
            try:
                cfg = ul.read_config(s)
            finally:
                s.close()
            self.mod_freq[p] = (eb.channel_mhz(cfg["chan"], cfg["air_code"], cfg["baud"]), eb.channel_step_mhz(cfg["air_code"], cfg["baud"]))
            self.log(f"{p}: {eb.describe(cfg)}")
            same = {k: cfg[k] for k in ("chan", "air_code", "baud", "power_dbm")} == {k: eb.parse_config(ref)[k] for k in ("chan", "air_code", "baud", "power_dbm")}
            self.log(f"{p}: " + ("uguale ai valori di progetto" if same else "DIVERSO dai valori di progetto (2430 MHz, 2M, 115200, 17 dBm)"))

    def do_scrivi(self):
        try:
            ports = self.ports_ab()
            p, mhz = self.params()
        except ValueError as e:
            return self.log(f"ERR {e}")
        self.start(f"Scrivi {mhz:g} MHz sui moduli", 3, lambda: self._scrivi(ports, p, mhz))

    def _scrivi(self, ports, p, mhz):
        for port in ports:
            s = open_wait(self.opener, port, 9600, "N", self.log, self.wait_timeout)
            try:
                got = ul.write_config(s, **p)
            finally:
                s.close()
            self.log(f"{port}: scritto {eb.build_config(**p).hex(' ')}")
            self.log(f"{port}: riletto: {eb.describe(got)}")
            ok = got["chan"] == p["chan"] and got["air_code"] == p["air_code"] and got["power_dbm"] == p["power_dbm"] and got["baud"] == p["baud"]
            self.log(f"{port}: " + ("OK, ora mettilo in MODO 0" if ok else "ERRORE: la rilettura non coincide con quanto scritto"))
            if ok:
                self.mod_freq[port] = (eb.channel_mhz(got["chan"], got["air_code"], got["baud"]), eb.channel_step_mhz(got["air_code"], got["baud"]))

    def do_rssi(self):
        try:
            port = self.ports_ab()[0]
            _, mhz = self.params()
            secs = float(self.v["secs"].get().replace(",", "."))
            baud = int(self.v["baud"].get())
        except ValueError as e:
            return self.log(f"ERR {e}")
        nota = f"{self.v['air'].get()}, {self.v['pot'].get()} dBm, {secs:g} s, misura da questo programma, byte grezzi non calibrati"     # Tk solo dal filo principale
        self.start(f"RSSI del canale a {mhz:g} MHz ({secs:g} s)", 1, lambda: self._rssi(port, baud, secs, mhz, nota))

    def _rssi(self, port, baud, secs, mhz, nota):
        self.log(f"RSSI: la misura è attribuita a {mhz:g} MHz (il campo Frequenza): il modulo deve essere stato scritto a quella frequenza.")
        s = open_wait(self.opener, port, baud, "N", self.log, self.wait_timeout)
        raw = b""
        try:
            t0 = time.monotonic()
            while time.monotonic() - t0 < secs:
                raw += s.read(64)
        finally:
            s.close()
        st = sp.rssi_stats(raw)
        if not st:
            return self.log("RSSI: nessun byte ricevuto (modo 1 non impostato, baud diverso da quello del modulo o porta sbagliata)")
        self.log(f"RSSI {mhz:g} MHz: {st['n']} byte in {secs:g} s (attesi circa {int(secs * 10)}); mediana {st['mediana']:g}, media {st['media']}, p90 {st['p90']}, "
                 f"max {st['max']} (byte grezzi, NON in dBm)")
        row = dict(mhz=mhz, mediana=st["mediana"], p90=st["p90"], max=st["max"], n=st["n"], data=datetime.date.today().isoformat(), nota=nota)
        self.measures.append(dict(row))
        try:
            sp.save_measure(self.user_measures, row)
            self.log(f"misura salvata in {self.user_measures}")
        except (OSError, ValueError) as e:
            self.log(f"misura non salvata: {e}")

    def do_prova(self):
        try:
            a, b = self.ports_ab(need_both=True)
            n, size, pause = int(self.v["frames"].get()), int(self.v["size"].get()), float(self.v["pause"].get().replace(",", "."))
            baud = int(self.v["baud"].get())
        except ValueError as e:
            return self.log(f"ERR {e}")
        self.start(f"Prova A→B ({n} frame da {size} byte)", 0, lambda: self._prova(a, b, baud, n, size, pause))

    def _prova(self, a, b, baud, n, size, pause):
        tx = open_wait(self.opener, a, baud, "N", self.log, self.wait_timeout)
        rx = open_wait(self.opener, b, baud, "N", self.log, self.wait_timeout)
        try:
            r = ul.run_link_test(tx, rx, n, size, interval_s=pause, wait_s=5.0, baud=baud)
        finally:
            tx.close()
            rx.close()
        self.log(ul.summary_line(r))

    def do_wifi(self):
        if self.busy:
            return
        self.busy = True
        for b in self.btn.values():
            b.state(["disabled"])

        def work():
            try:
                self.nets, self.wifi_err = self.scan()
                self.log(f"Wi-Fi: {len(self.nets)} reti a 2,4 GHz viste da questo PC" + (f" ({self.wifi_err})" if self.wifi_err else ""))
            finally:
                self.q.put(("draw",))
                self.q.put(("idle",))
        threading.Thread(target=work, daemon=True).start()

    # ---- disegno ----------------------------------------------------------------------------------------------------------------------
    def x(self, mhz):
        return self.L + (mhz - 2400) / 100.0 * self.W

    def draw(self):
        c = self.cv
        c.delete("all")
        c.create_text(8, 10, anchor="w", text="Spettro 2400-2500 MHz", font=("TkDefaultFont", 10, "bold"))
        for m in range(2400, 2501, 5):
            big = m % 10 == 0
            c.create_line(self.x(m), 32 if big else 36, self.x(m), 40, fill="black")
            if big and m % 20 == 0 or m in (2450, 2500):
                c.create_text(self.x(m), 24, text=str(m), font=("TkDefaultFont", 8))
        # riga 1: occupazione Wi-Fi vista dal PC
        c.create_text(8, 62, anchor="w", text="Wi-Fi visto dal PC")
        occ = sp.occupancy(self.nets)
        for f, val in occ[:-1]:
            c.create_rectangle(self.x(f), 48, self.x(f + 1), 78, fill=sp.color_for(val), outline="")
        c.create_rectangle(self.x(2400), 48, self.x(2500), 78, outline="#888")
        if not self.nets:
            c.create_text(self.x(2450), 63, text=self.wifi_err or "nessuna rete Wi-Fi letta (premi «Aggiorna Wi-Fi»)", fill="#555")
        # riga 2: canali Wi-Fi
        c.create_text(8, 118, anchor="w", text="Canali Wi-Fi 1-13")
        counts = sp.channel_counts(self.nets)
        for ch in sp.WIFI_CHANNELS:
            ctr = sp.wifi_center(ch)
            y = 88 + ((ch - 1) % 3) * 30
            sig = max([s for (m, s) in self.nets if abs(m - ctr) <= 2.5] or [0.0])
            main = ch in (1, 6, 11)
            c.create_rectangle(self.x(ctr - 10), y, self.x(ctr + 10), y + 24, fill=sp.color_for(sig) if sig else "#f2f2f2", outline="black" if main else "#999", width=2 if main else 1)
            c.create_text(self.x(ctr), y + 12, text=f"{ch}" + (f" ({counts[ch]})" if counts[ch] else ""), font=("TkDefaultFont", 8))
        # riga 3: il modulo
        y0 = 200
        c.create_text(8, y0 + 40, anchor="w", text="Modulo E28")
        c.create_rectangle(self.x(2400), y0 + 25, self.x(2450), y0 + 55, fill="#cfe3ff", outline="#557")
        c.create_rectangle(self.x(2450), y0 + 25, self.x(2500), y0 + 55, fill="#ececec", outline="#999")
        c.create_text(self.x(2425), y0 + 17, text="banda di lavoro 2400-2450 MHz", fill="#335", font=("TkDefaultFont", 8))
        c.create_text(self.x(2475), y0 + 17, text="oltre 2450 (non usata)", fill="#777", font=("TkDefaultFont", 8))
        try:
            code, baud = AIR_CHOICES[self.v["air"].get()], int(self.v["baud"].get())
            for f in sp.grid_mhz(code, baud, 2400, 2500):
                c.create_line(self.x(f), y0 + 55, self.x(f), y0 + 62, fill="#335")
            p, mhz = self.params()
            step = eb.channel_step_mhz(code, baud)
            c.create_rectangle(self.x(mhz - step / 2), y0 + 25, self.x(mhz + step / 2), y0 + 55, fill="#ff9999", outline="red", width=2, stipple="gray50")
            c.create_text(self.x(mhz), y0 + 70, text=f"scelto {mhz:g} MHz (passo {step:g} MHz)", fill="red", font=("TkDefaultFont", 8))
        except (ValueError, KeyError):
            pass
        for m in self.measures:
            xx = self.x(m["mhz"])
            c.create_polygon(xx, y0 + 33, xx + 6, y0 + 40, xx, y0 + 47, xx - 6, y0 + 40, fill="#1a7f37", outline="black")
            c.create_text(xx, y0 + 52 - 22, text=f"{m['mediana']:g}", fill="#0a4d1f", font=("TkDefaultFont", 7))
        for port, (mhz, step) in self.mod_freq.items():
            lab = "A" if port == self.v["a"].get() else "B" if port == self.v["b"].get() else "?"
            c.create_text(self.x(mhz), y0 + 84, text=f"▲{lab} {mhz:g}", fill="#7a1fa2", font=("TkDefaultFont", 8))
        # legenda
        yl = 305
        for i in range(101):
            c.create_rectangle(self.L + i * 2, yl, self.L + i * 2 + 2, yl + 10, fill=sp.color_for(i), outline="")
        c.create_text(self.L - 6, yl + 5, anchor="e", text="libero")
        c.create_text(self.L + 208, yl + 5, anchor="w", text="occupato (qualità 0-100 delle reti Wi-Fi viste dal PC, non dBm)")
        c.create_text(self.L, yl + 24, anchor="w", text="Canali Wi-Fi: larghezza nominale 20 MHz, il numero fra parentesi è quante reti il PC vede (1, 6 e 11 non si sovrappongono).", font=("TkDefaultFont", 8))
        c.create_text(self.L, yl + 38, anchor="w", text="Rombi verdi = RSSI misurato dal modulo (mediana del byte grezzo, non in dBm); ▲ = frequenza letta o scritta sul modulo. "
                      "Larghezza occupata dal segnale del modulo: non nota.", font=("TkDefaultFont", 8))
        c.create_text(self.L, yl + 52, anchor="w", text="Il modulo non ha uno spettro: l'RSSI si legge un canale alla volta (modo 1). La barra Wi-Fi è una stima dal PC, non una misura del modulo.",
                      font=("TkDefaultFont", 8))


def main():
    import tkinter as tk
    root = tk.Tk()
    app = App(root)
    root.after(300, app.do_wifi)
    root.mainloop()


if __name__ == "__main__":
    main()
