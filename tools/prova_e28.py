#!/usr/bin/env python3
"""Prova dei moduli a 2,4 GHz Ebyte E28-2G4T27SX da riga di comando (docs/modulo-2g4-uart.md, sezione 8 «Da fare con i moduli veri»).
Usa la stessa logica della scheda «Modulo 2,4 GHz (UART)» dell'app (app/volora_misure/uartlink.py, tools/ebyte_e28.py, tools/uart_frame.py).
Serve pyserial (pip install pyserial). Provato sul PC con moduli finti (tests/app/test_prova_e28.py), NON con moduli veri.

PRUDENZE (docs/modulo-2g4-uart.md sez. 7: limiti tecnici): a 27 dBm il trasmettitore puo' danneggiare il ricevitore dell'altro modulo se sono vicini:
attenuatore di almeno 20-30 dB in serie o potenza ridotta (--potenza 17). Antenna sempre collegata prima di trasmettere. 500 mA in TX: alimentazione adeguata.

Modi (M2 M1 M0): 3 = configurazione (1 1 1, seriale fissa 9600 8N1); 0 = trasmissione (1 0 0). Il cambio di modo si fa sui ponticelli della scheda di prova
con il modulo SPENTO o con AUX alto; i comandi che chiedono un modo lo dicono e aspettano INVIO (--si salta l'attesa).

Comandi:
  porte                              elenca le porte seriali
  leggi PORTA                        (modo 3) legge parametri (C1) e versione (C3) e li confronta con i valori di fabbrica del manuale
  scrivi PORTA [--canale N] [--aria CODICE] [--potenza dBm] [--baud B] [--lbt] ...   (modo 3) scrive e rilegge
  prova PORTA_TX PORTA_RX [--frame N] [--byte N] [--pausa s] [--baud B]    (modo 0) A->B con i due moduli su questo computer: ricevuti, CRC, kbit/s, latenza
  pacchetto PORTA_TX PORTA_RX        (modo 0) frame di 20..400 byte: da quale lunghezza il modulo spezza il pacchetto d'aria (limite dichiarato 121)
  giri PORTA_TX PORTA_RX --aria-lista 3,4,5,6,7 [--mhz 2430]   guidata (stessa frequenza a ogni velocita', il canale si calcola; rifiuta frequenze fuori banda o fuori griglia): per ogni velocita' d'aria riconfigura i due moduli (modo 3), poi prova (modo 0); salva il CSV
  rssi PORTA [--secondi S]           (modo 1) mostra i byte grezzi dell'RSSI del canale (il formato va capito con una lettura vera)
  ascolta PORTA / invia PORTA        solo ascolto o solo invio, per due computer diversi
  eco PORTA                          stazione FISSA: rimanda ogni frame (con i suoi contatori) a chi misura; si ferma con Ctrl-C
  distanza PORTA                     stazione MOBILE: manda un frame alla volta, aspetta la risposta; tempo di andata e ritorno, perdita
                                     di andata e di ritorno; riga nel CSV con il punto e la distanza (--punto, --km); --frame 0 = fino a Ctrl-C
Tutti i risultati sono anche scritti in un CSV (--csv FILE, di base prova_e28_<data>.csv)."""
import argparse
import csv
import datetime
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "app"))
import ebyte_e28 as eb  # noqa: E402
from volora_misure import uartlink as ul  # noqa: E402

FACTORY = dict(addr=0, parity="8N1", baud=9600, air_code=3, chan=0x18, fixed=False, power_dbm=27)       # manuale: C0 00 00 13 18 04 (LBT, push-pull da leggere)
CSV_COLUMNS = ["tempo", "prova", "aria", "canale", "baud", "frame", "byte", "inviati", "ricevuti", "crc_scartati", "contenuto_sbagliato", "perdita_pct", "kbit_s", "lat_medio_ms", "lat_max_ms", "note"]

opener = lambda port, baud, parity: ul.SerialStream(port, baud, parity)       # sostituibile nelle prove  # noqa: E731
ask = lambda msg: input(msg)                                                  # noqa: E731
out = print


def wait_mode(msg, yes):
    out(msg)
    if not yes:
        ask("   ... fatto? premi INVIO: ")


def read_version(stream, timeout=2.0):
    stream.write(eb.CMD_VERSION)
    got = b""
    t0 = time.monotonic()
    while time.monotonic() - t0 < timeout:
        c = stream.read(32)
        got += c
        if not c and got:
            break
    return got


def cmd_porte(a):
    from serial.tools import list_ports
    ports = list(list_ports.comports())
    for p in ports:
        out(f"{p.device}\t{p.description}")
    if not ports:
        out("nessuna porta seriale trovata (adattatore USB collegato? permessi: gruppo dialout)")
    return 0


def check_cfg(cfg):
    diff = [f"{k}: letto {cfg[k]!r}, di fabbrica {v!r}" for k, v in FACTORY.items() if cfg[k] != v]
    return diff


def cmd_leggi(a):
    wait_mode("Metti il modulo in MODO 3 (configurazione: M2 M1 M0 = 1 1 1; seriale fissa 9600 8N1).", a.si)
    s = opener(a.porta, 9600, "N")
    try:
        try:
            cfg = ul.read_config(s)
        except Exception as e:      # noqa: BLE001
            out(f"ERR nessuna risposta valida a C1 C1 C1 ({e}): modo 3? 9600 8N1? TX/RX incrociati? alimentazione?")
            return 1
        out("parametri: " + eb.describe(cfg))
        diff = check_cfg(cfg)
        out("uguale ai valori di fabbrica del manuale" if not diff else "diverso dai valori di fabbrica: " + "; ".join(diff))
        v = read_version(s)
        out("versione (C3 C3 C3), byte grezzi: " + (v.hex(" ") if v else "nessuna risposta (il manuale dice di usare il modo 3)"))
    finally:
        s.close()
    return 0


def cmd_scrivi(a):
    if a.canale is None:                            # di base si ragiona in MHz: il canale si calcola dalla velocita' d'aria
        a.canale, err = chan_for_mhz(a.mhz, a.aria, a.baud)
        if err:
            out(f"ERR {err}")
            return 2
    p = dict(addr=a.indirizzo, parity=a.parita, baud=a.baud, air_code=a.aria, chan=a.canale, fixed=False, lbt=a.lbt, power_dbm=a.potenza)
    try:
        cmd = eb.build_config(**p)
    except ValueError as e:
        out(f"ERR {e}")
        return 2
    if a.canale > eb.max_channel(a.aria, a.baud):
        out(f"ATTENZIONE: il canale {a.canale} con questa velocita' d'aria esce da 2400-2500 MHz (ultimo canale valido {eb.max_channel(a.aria, a.baud)})")
        return 2
    mhz = eb.channel_mhz(a.canale, a.aria, a.baud)
    if not 2400 <= mhz <= 2450 and not a.fuori_banda:
        out(f"ERR {mhz} MHz e' fuori dalla banda dei radioamatori (2400-2450 MHz): usa un canale dentro, o --fuori-banda per una prova a banco")
        return 2
    wait_mode("Metti il modulo in MODO 3 (configurazione).", a.si)
    s = opener(a.porta, 9600, "N")
    try:
        got = ul.write_config(s, **p)
    except Exception as e:      # noqa: BLE001
        out(f"ERR scrittura o rilettura non riuscita ({e})")
        return 1
    finally:
        s.close()
    out("scritto: " + cmd.hex(" "))
    out("riletto: " + eb.describe(got))
    return 0 if got["chan"] == a.canale and got["air_code"] == a.aria and got["power_dbm"] == a.potenza else 1


def row_from(r, prova, aria="", canale="", baud="", note=""):
    return dict(tempo=datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"), prova=prova, aria=aria, canale=canale, baud=baud, frame=r["sent"], byte=r["size"], inviati=r["sent"],
                ricevuti=r["ok"], crc_scartati=r["bad_crc"], contenuto_sbagliato=r["bad_content"], perdita_pct=round(r["loss_pct"], 1), kbit_s=round(r["bps"] / 1000, 2),
                lat_medio_ms="" if r["lat_mean_ms"] is None else round(r["lat_mean_ms"]), lat_max_ms="" if r["lat_max_ms"] is None else round(r["lat_max_ms"]), note=note)


def one_test(tx_port, rx_port, baud, count, size, pause, wait):
    tx, rx = opener(tx_port, baud, "N"), opener(rx_port, baud, "N")
    try:
        return ul.run_link_test(tx, rx, count, size, interval_s=pause, wait_s=wait, baud=baud)
    finally:
        tx.close()
        rx.close()


def save_csv(path, rows):
    new = not os.path.exists(path)
    with open(path, "a", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=CSV_COLUMNS, delimiter=";")
        if new:
            w.writeheader()
        w.writerows(rows)
    out(f"risultati salvati in {path}")


def cmd_prova(a):
    wait_mode("Metti TUTTI E DUE i moduli in MODO 0 (trasmissione: M2 M1 M0 = 1 0 0), con l'attenuatore o la potenza ridotta (docs/modulo-2g4-uart.md sez. 7).", a.si)
    r = one_test(a.porta_tx, a.porta_rx, a.baud, a.frame, a.byte, a.pausa, a.attesa)
    out(ul.summary_line(r) + f"  (byte sul filo per frame: {r['wire_bytes']})")
    save_csv(a.csv, [row_from(r, "A->B", baud=a.baud)])
    return 0 if r["ok"] else 1


def cmd_pacchetto(a):
    wait_mode("Metti TUTTI E DUE i moduli in MODO 0 (trasmissione).", a.si)
    rows = []
    for size in (20, 60, 100, 110, 116, 117, 121, 122, 130, 160, 200, 250, 300, 400):
        r = one_test(a.porta_tx, a.porta_rx, a.baud, a.frame, size, a.pausa, a.attesa)
        out(f"payload {size:3d} byte (sul filo {r['wire_bytes']:3d}): {ul.summary_line(r)}")
        rows.append(row_from(r, "pacchetto", baud=a.baud, note=f"filo {r['wire_bytes']}"))
    out("Se da una certa lunghezza arrivano 0 frame interi o i CRC scartati salgono, il modulo spezza il pacchetto d'aria (limite dichiarato: 121 byte sul filo).")
    save_csv(a.csv, rows)
    return 0


def chan_for_mhz(mhz, code, baud):
    """(CHAN, errore): il canale che da' esattamente `mhz` a questa velocita' d'aria, oppure il motivo per cui non c'e'."""
    if not 2400 <= mhz <= 2450:
        return None, f"{mhz} MHz e' fuori dalla banda dei radioamatori (2400-2450 MHz)"
    step = eb.channel_step_mhz(code, baud)
    chan = round((mhz - 2400) / step)
    if abs(2400 + chan * step - mhz) > 1e-6:
        near = [2400 + c * step for c in (chan - 1, chan, chan + 1) if 0 <= 2400 + c * step <= 2450]
        return None, f"a {eb.AIR_NAMES[code]} la griglia e' di {step:g} MHz: {mhz} MHz non c'e' (vicine: {', '.join(f'{x:g}' for x in near)} MHz)"
    return chan, None


def cmd_giri(a):
    rows = []
    codes = [int(x) for x in a.aria_lista.split(",")]
    plan = []
    for code in codes:
        if not 1 <= code <= 7:
            out(f"ERR velocita' d'aria {code}: valida 1-7")
            return 2
        chan, err = chan_for_mhz(a.mhz, code, a.baud)
        if err:
            out(f"ERR {err}")
            return 2
        plan.append((code, chan))
    for code, chan in plan:
        wait_mode(f"-- velocita' {eb.AIR_NAMES[code]}: metti i DUE moduli in MODO 3 per riconfigurarli ({eb.channel_mhz(chan, code, a.baud):g} MHz, canale {chan}).", a.si)
        for port in (a.porta_tx, a.porta_rx):
            s = opener(port, 9600, "N")
            try:
                got = ul.write_config(s, addr=0, parity="8N1", baud=a.baud, air_code=code, chan=chan, fixed=False, lbt=a.lbt, power_dbm=a.potenza)
            finally:
                s.close()
            out(f"   {port}: " + eb.describe(got))
        wait_mode("   ora i DUE moduli in MODO 0 (trasmissione).", a.si)
        r = one_test(a.porta_tx, a.porta_rx, a.baud, a.frame, a.byte, a.pausa, a.attesa)
        out(f"   {eb.AIR_NAMES[code]}: {ul.summary_line(r)}")
        rows.append(row_from(r, "giro", aria=eb.AIR_NAMES[code], canale=chan, baud=a.baud, note=f"{a.mhz:g} MHz"))
    save_csv(a.csv, rows)
    return 0


def cmd_rssi(a):
    wait_mode("Metti il modulo in MODO 1 (RSSI: M2 M1 M0 = 1 0 1).", a.si)
    s = opener(a.porta, a.baud, "N")
    raw = b""
    try:
        t0 = time.monotonic()
        while time.monotonic() - t0 < a.secondi:
            raw += s.read(64)
    finally:
        s.close()
    out(f"{len(raw)} byte in {a.secondi} s (attesi circa {int(a.secondi * 10)} byte se e' 1 byte ogni 100 ms)")
    out("byte grezzi (HEX): " + raw.hex(" "))
    if raw:
        out(f"valori distinti: {sorted(set(raw))}  (il manuale dice «HEX complement»: confronta con la qualita' del canale)")
    return 0


def cmd_ascolta(a):
    wait_mode("Modulo in MODO 0.", a.si)
    s = opener(a.porta, a.baud, "N")
    try:
        r = ul.run_rx(s, a.frame, a.frame * max(a.pausa, 0.05) + a.attesa + 30, idle_s=a.attesa)
    finally:
        s.close()
    out(f"UARTSUM ricevuti={r['ok']} crc_scartati={r['bad_crc']} contenuto_sbagliato={r['bad_content']}")
    return 0


def cmd_invia(a):
    wait_mode("Modulo in MODO 0.", a.si)
    s = opener(a.porta, a.baud, "N")
    try:
        sent, dur = ul.run_tx(s, a.frame, a.byte, a.pausa)
    finally:
        s.close()
    out(f"UARTSUM inviati={sent} in {dur:.1f} s")
    return 0


def run_until_ctrl_c(fn, stop):
    """Esegue fn() in un filo e aspetta; con Ctrl-C alza `stop` e aspetta che finisca (i risultati non si perdono). Ritorna il risultato di fn."""
    import threading
    res = {}
    th = threading.Thread(target=lambda: res.update(r=fn()), daemon=True)
    th.start()
    try:
        while th.is_alive():
            th.join(0.2)
    except KeyboardInterrupt:
        out("Ctrl-C: mi fermo e riporto i risultati...")
        stop.set()
        th.join(60)
    return res.get("r")


def cmd_eco(a):
    import threading
    wait_mode("Stazione FISSA: modulo in MODO 0 (stesso canale e stessa velocita' d'aria dell'altra stazione). Ctrl-C per fermare.", a.si)
    s = opener(a.porta, a.baud, "N")
    stop = threading.Event()
    try:
        r = run_until_ctrl_c(lambda: ul.run_echo(s, stop, on_event=lambda e: out(f"sessione {e['sid']:5d}  frame {e['seq']:5d}  ({e['size']} byte)  ricevuti {e['rx_ok']}  scartati {e['rx_bad']}")), stop)
    finally:
        s.close()
    out(f"ECO frame_ricevuti={r['pings']} risposte={r['replied']} sessioni={r['sessions']} crc_scartati={r['bad_crc']} altri_frame={r['foreign']}")
    return 0


def cmd_distanza(a):
    import threading
    wait_mode("Stazione MOBILE: modulo in MODO 0, stesso canale e stessa velocita' d'aria della stazione fissa (che lancia 'eco'). Ctrl-C per fermare.", a.si)
    s = opener(a.porta, a.baud, "N")
    stop = threading.Event()

    def show(k, rtt, late):
        out(f"frame {k:5d}: " + ("nessuna risposta" if rtt is None else f"risposta in {rtt:.0f} ms" + (" (tardiva)" if late else "")))
    try:
        r = run_until_ctrl_c(lambda: ul.run_ping(s, a.frame, a.byte, a.pausa, a.attesa, stop, on_reply=show), stop)
    finally:
        s.close()
    out(ul.ping_summary_line(r) + f"  (byte sul filo per frame: {r['wire_bytes']})")
    if r["sent"]:
        ul.save_dist_csv(a.csv_distanza, [ul.dist_row(r, a.punto, a.km, a.baud, a.nota)])
        out(f"risultati salvati in {a.csv_distanza}")
    return 0 if r["replies"] else 1


def build_parser():
    ap = argparse.ArgumentParser(description="Prova dei moduli E28 a 2,4 GHz", formatter_class=argparse.RawDescriptionHelpFormatter, epilog=__doc__)
    ap.add_argument("--si", action="store_true", help="non aspettare INVIO dopo la richiesta di cambio modo")
    ap.add_argument("--csv", default="prova_e28_%s.csv" % datetime.date.today().isoformat())
    sub = ap.add_subparsers(dest="cmd", required=True)

    def common(p, tx_rx=True):
        p.add_argument("--baud", type=int, default=9600, choices=eb.BAUDS)
        p.add_argument("--frame", type=int, default=50, help="quanti frame (50)")
        p.add_argument("--byte", type=int, default=100, help="byte di payload per frame (100)")
        p.add_argument("--pausa", type=float, default=0.05, help="secondi fra i frame (0,05)")
        p.add_argument("--attesa", type=float, default=5.0, help="secondi di attesa dell'ultimo frame (5)")

    sub.add_parser("porte").set_defaults(f=cmd_porte)
    p = sub.add_parser("leggi"); p.add_argument("porta"); p.set_defaults(f=cmd_leggi)           # noqa: E702
    p = sub.add_parser("scrivi"); p.add_argument("porta")                                      # noqa: E702
    R = eb.REFERENCE                                # impostazione di riferimento (ebyte_e28.REFERENCE): senza opzioni si scrive questa
    p.add_argument("--mhz", type=float, default=R["mhz"], help="frequenza in MHz (%g): il canale si calcola dalla velocita' d'aria" % R["mhz"])       # noqa: E702
    p.add_argument("--canale", type=int, default=None, help="numero di canale: da' la precedenza a --mhz")                                          # noqa: E702
    p.add_argument("--aria", type=int, default=R["air_code"], help="codice velocita' d'aria 0-7 (%d = %s; 3 = 10k)" % (R["air_code"], eb.AIR_NAMES[R["air_code"]]))   # noqa: E702
    p.add_argument("--potenza", type=int, default=R["power_dbm"], choices=eb.POWERS_DBM); p.add_argument("--baud", type=int, default=R["baud"], choices=eb.BAUDS)      # noqa: E702
    p.add_argument("--parita", default=R["parity"], choices=("8N1", "8O1", "8E1")); p.add_argument("--indirizzo", type=int, default=R["addr"])           # noqa: E702
    p.add_argument("--lbt", action="store_true"); p.add_argument("--fuori-banda", action="store_true", dest="fuori_banda"); p.set_defaults(f=cmd_scrivi)   # noqa: E702
    for name, fn in (("prova", cmd_prova), ("pacchetto", cmd_pacchetto)):
        p = sub.add_parser(name); p.add_argument("porta_tx"); p.add_argument("porta_rx"); common(p); p.set_defaults(f=fn)       # noqa: E702
    p = sub.add_parser("giri"); p.add_argument("porta_tx"); p.add_argument("porta_rx"); common(p)                                  # noqa: E702
    p.add_argument("--aria-lista", default="3,4,5,6,7", dest="aria_lista"); p.add_argument("--mhz", type=float, default=2430.0, help="frequenza in MHz (2430): il canale si calcola per ogni velocita'")    # noqa: E702
    p.add_argument("--potenza", type=int, default=17, choices=eb.POWERS_DBM); p.add_argument("--lbt", action="store_true"); p.set_defaults(f=cmd_giri)   # noqa: E702
    p = sub.add_parser("rssi"); p.add_argument("porta"); p.add_argument("--secondi", type=float, default=10.0); p.add_argument("--baud", type=int, default=9600)   # noqa: E702
    p.set_defaults(f=cmd_rssi)
    for name, fn in (("ascolta", cmd_ascolta), ("invia", cmd_invia)):
        p = sub.add_parser(name); p.add_argument("porta"); common(p); p.set_defaults(f=fn)                                          # noqa: E702
    p = sub.add_parser("eco"); p.add_argument("porta"); p.add_argument("--baud", type=int, default=9600, choices=eb.BAUDS); p.set_defaults(f=cmd_eco)   # noqa: E702
    p = sub.add_parser("distanza"); p.add_argument("porta"); common(p)                                                             # noqa: E702
    p.add_argument("--punto", default="", help="nome del punto di misura"); p.add_argument("--km", type=float, default=None, help="distanza dalla stazione fissa, km")   # noqa: E702
    p.add_argument("--nota", default="", help="nota libera (potenza, antenne, ostacoli...)")                                      # noqa: E702
    p.add_argument("--csv-distanza", default="distanza_e28_%s.csv" % datetime.date.today().isoformat(), dest="csv_distanza")   # noqa: E702
    p.set_defaults(f=cmd_distanza)
    return ap


def main(argv=None):
    a = build_parser().parse_args(argv)
    return a.f(a)


if __name__ == "__main__":
    sys.exit(main())
