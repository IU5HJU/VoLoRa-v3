"""Prove della prova di collegamento con moduli UART finti: python3 tests/app/test_uartlink.py"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "app"))
from volora_misure import uartlink as ul  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


p = ul.make_payload(7, 50, 100, 1234)
check(len(p) == 100 and ul.check_payload(p) == (7, 50, 1234), "payload di prova: 100 byte, intestazione e riempimento verificabili")
bad = bytearray(p)
bad[50] ^= 1
check(ul.check_payload(bytes(bad)) is None, "un byte rovinato nel riempimento viene riconosciuto")

pair = ul.FakeModulePair(loss=0.0, seed=1)
r = ul.run_link_test(pair.a, pair.b, 30, 100, interval_s=0.005, wait_s=1.0)
check(r["sent"] == 30 and r["ok"] == 30 and r["loss_pct"] == 0.0 and r["bad_crc"] == 0, f"collegamento senza perdite: 30 su 30 ({ul.summary_line(r)})")
check(r["lat_mean_ms"] is not None and 0 <= r["lat_mean_ms"] < 500 and r["bps"] > 0, f"latenza media {r['lat_mean_ms']:.0f} ms, velocita' {r['bps'] / 1000:.1f} kbit/s")

pair = ul.FakeModulePair(loss=0.3, seed=2)
r = ul.run_link_test(pair.a, pair.b, 60, 100, interval_s=0.003, wait_s=1.0)
check(0 < r["ok"] < 60 and 10 < r["loss_pct"] < 60 and r["bad_content"] == 0, f"con il 30 % di pacchetti d'aria persi: {r['ok']} su 60 ricevuti, nessun contenuto sbagliato")

pair = ul.FakeModulePair(corrupt=0.5, seed=3)
r = ul.run_link_test(pair.a, pair.b, 60, 100, interval_s=0.003, wait_s=1.0)
check(r["bad_crc"] >= 5 and r["bad_content"] == 0 and r["ok"] + r["bad_crc"] >= 40, f"con byte rovinati: {r['bad_crc']} scartati dal CRC, nessuno accettato per errore")

pair = ul.FakeModulePair(loss=0.0, seed=4, air_max=60)
r = ul.run_link_test(pair.a, pair.b, 20, 200, interval_s=0.01, wait_s=1.0)
check(r["ok"] == 20, "frame piu' lunghi del pacchetto d'aria (60 byte): rimessi insieme dal flusso, 20 su 20")
# seriale lenta e frame lunghi (moduli veri, 11/12/2026): la finestra di ascolto non deve chiudere prima della fine dell'invio
pair = ul.FakeModulePair(loss=0.0, seed=5, bps=96000)
r = ul.run_link_test(pair.a, pair.b, 50, 250, interval_s=0.005, wait_s=0.3, baud=96000)
check(r["ok"] == 50 and r["bad_crc"] == 0, f"seriale lenta, 50 frame da 250 byte, attesa corta: {r['ok']} su 50 ({ul.summary_line(r)})")
check(r["lat_mean_ms"] is not None and r["lat_mean_ms"] >= 0, f"latenza mai negativa ({r['lat_mean_ms']:.0f} ms)")
# frame in ritardo di una prova: lo svuotamento li butta, non finiscono nella successiva
pair = ul.FakeModulePair(delay_s=0.3, seed=6)
pair.a.write(b"x" * 100)
ul.drain(pair.b, quiet_s=0.5)
check(pair.b.rx.empty() and pair.b.read() == b"", "drain: i byte in ritardo sono letti e buttati")
# la finestra si allunga finche' arrivano dati (aria piu' lenta della seriale)
pair = ul.FakeModulePair(loss=0.0, seed=7, bps=96000, delay_s=0.0)
res = {}
import threading  # noqa: E402
th = threading.Thread(target=lambda: res.update(r=ul.run_rx(pair.b, 20, 0.3, idle_s=0.5)), daemon=True)
th.start()
ul.run_tx(pair.a, 20, 250, 0.0)
th.join(30)
check(res["r"]["ok"] == 20, f"run_rx: finestra minima 0,3 s ma i dati arrivano per piu' tempo: {res['r']['ok']} su 20")
# configurazione del modulo (finto)
m = ul.FakeConfigModule()
c = ul.read_config(m)
check(c["baud"] == 9600 and c["air_code"] == 3 and c["chan"] == 0x18 and c["power_dbm"] == 27, "lettura dei parametri di fabbrica (C1 C1 C1)")
c2 = ul.write_config(m, chan=30, air_code=4, baud=115200, lbt=True, power_dbm=20)
check(c2["chan"] == 30 and c2["air_code"] == 4 and c2["baud"] == 115200 and c2["lbt"] and c2["power_dbm"] == 20, "scrittura e rilettura dei parametri (C0)")
# ---- prova a distanza: risponditore (stazione fissa) e ping (stazione mobile), un modulo per computer ----
import random  # noqa: E402
import time  # noqa: E402
pp = ul.make_ping(5, 9, 20, 100, 1234)
check(len(pp) == 100 and ul.check_ping(pp)["kind"] == "ping" and ul.check_ping(pp)["seq"] == 9 and ul.check_ping(pp)["t_ms"] == 1234, "ping: 100 byte, intestazione e riempimento verificabili")
bad = bytearray(pp)
bad[60] ^= 1
check(ul.check_ping(bytes(bad)) is None and ul.check_ping(ul.make_payload(1, 2, 50, 0)) is None, "ping: byte rovinato o frame di un'altra prova rifiutati")
check(len(ul.make_ping(1, 1, 1, 3, 0)) == ul.PING_MIN, "ping: lunghezza minima 16 byte")


def drop(end, p, seed):
    """Fa perdere una frazione p dei frame scritti da questo estremo (perdita in una sola direzione)."""
    rng, orig = random.Random(seed), end.write
    end.write = lambda d: None if rng.random() < p else orig(d)


def start_echo(end, **kw):
    stop = threading.Event()
    res = {}
    th = threading.Thread(target=lambda: res.update(r=ul.run_echo(end, stop, **kw)), daemon=True)
    th.start()
    return stop, th, res


pair = ul.FakeModulePair(seed=11)
stop_e, th_e, res_e = start_echo(pair.b)
events = []
r = ul.run_ping(pair.a, 20, 100, interval_s=0.0, timeout_s=1.0, on_reply=lambda k, rtt, late: events.append((k, rtt, late)))
check(r["sent"] == 20 and r["replies"] == 20 and r["loss_pct"] == 0 and r["fwd_loss_pct"] == 0 and r["ret_loss_pct"] == 0, f"ping senza perdite: 20 su 20 ({ul.ping_summary_line(r)})")
check(r["rtt_min_ms"] > 0 and r["rtt_max_ms"] < 500 and len(events) == 20 and all(e[1] is not None and not e[2] for e in events), "ping: tempo di andata e ritorno misurato su ogni frame, nessuna risposta tardiva")
check(r["resp_ok"] == 20 and r["resp_bad"] == 0, "ping: il risponditore dice di aver ricevuto 20 frame e scartato 0")
# seconda sessione sullo stesso risponditore: i contatori ripartono
r2 = ul.run_ping(pair.a, 7, 60, timeout_s=1.0)
check(r2["replies"] == 7 and r2["resp_ok"] == 7, f"nuova sessione: contatori del risponditore da zero ({r2['resp_ok']} su 7)")
stop_e.set(); th_e.join(5)
check(res_e["r"]["pings"] == 27 and res_e["r"]["replied"] == 27 and res_e["r"]["sessions"] == 2, "risponditore: 27 frame, 27 risposte, 2 sessioni")

# perdita solo all'andata
pair = ul.FakeModulePair(seed=12)
drop(pair.a, 0.4, 1)
stop_e, th_e, res_e = start_echo(pair.b)
r = ul.run_ping(pair.a, 40, 100, timeout_s=0.15)
stop_e.set(); th_e.join(5)
check(0 < r["replies"] < 40 and 10 < r["fwd_loss_pct"] < 70 and r["ret_loss_pct"] == 0, f"perdita solo all'andata: andata {r['fwd_loss_pct']:.0f} %, ritorno {r['ret_loss_pct']:.0f} %")
# perdita solo al ritorno
pair = ul.FakeModulePair(seed=13)
drop(pair.b, 0.4, 2)
stop_e, th_e, res_e = start_echo(pair.b)
r = ul.run_ping(pair.a, 40, 100, timeout_s=0.15)
stop_e.set(); th_e.join(5)
check(0 < r["replies"] < 40 and r["fwd_loss_pct"] == 0 and 10 < r["ret_loss_pct"] < 70, f"perdita solo al ritorno: andata {r['fwd_loss_pct']:.0f} %, ritorno {r['ret_loss_pct']:.0f} %")
# nessuna risposta: direzione sconosciuta
pair = ul.FakeModulePair(seed=14)
r = ul.run_ping(pair.a, 3, 100, timeout_s=0.1)
check(r["replies"] == 0 and r["loss_pct"] == 100 and r["fwd_loss_pct"] is None and r["rtt_mean_ms"] is None and "andata=?%" in ul.ping_summary_line(r), "nessun risponditore: 0 risposte, direzione sconosciuta ('?'), nessun tempo")
# byte rovinati sull'aria: mai accettati per errore
pair = ul.FakeModulePair(corrupt=0.3, seed=15)
stop_e, th_e, res_e = start_echo(pair.b)
r = ul.run_ping(pair.a, 40, 100, timeout_s=0.15)
stop_e.set(); th_e.join(5)
check(r["replies"] <= 40 and (r["bad_crc"] + res_e["r"]["bad_crc"]) >= 3, f"byte rovinati: {r['bad_crc']} scartati qui e {res_e['r']['bad_crc']} dal risponditore, mai accettati")
# risposte tardive (andata e ritorno piu' lunghi del tempo massimo): contano e portano il loro tempo vero
pair = ul.FakeModulePair(delay_s=0.25, seed=16)
stop_e, th_e, res_e = start_echo(pair.b)
ev = []
r = ul.run_ping(pair.a, 5, 100, timeout_s=0.2, on_reply=lambda k, rtt, late: ev.append((k, rtt, late)))
stop_e.set(); th_e.join(5)
check(r["replies"] >= 2 and any(e[2] and e[1] > 400 for e in ev), f"risposte tardive: {r['replies']} su 5 contate, con il tempo vero (>400 ms)")
# fino a Ferma (count = 0)
pair = ul.FakeModulePair(seed=17)
stop_e, th_e, res_e = start_echo(pair.b)
stop_p = threading.Event()
resp = {}
th_p = threading.Thread(target=lambda: resp.update(r=ul.run_ping(pair.a, 0, 50, interval_s=0.05, timeout_s=0.5, stop=stop_p)), daemon=True)
th_p.start()
time.sleep(0.8)
stop_p.set(); th_p.join(10)
stop_e.set(); th_e.join(5)
check(not th_p.is_alive() and resp["r"]["sent"] >= 3 and resp["r"]["replies"] >= resp["r"]["sent"] - 1, f"count 0: va avanti fino a Ferma ({resp['r']['sent']} frame, {resp['r']['replies']} risposte)")
# il risponditore ignora i frame di altre prove e si ferma da solo dopo `idle_s`
pair = ul.FakeModulePair(seed=18)
ul.run_tx(pair.a, 3, 50)
rr = ul.run_echo(pair.b, idle_s=0.5)
check(rr["foreign"] == 3 and rr["replied"] == 0, "risponditore: 3 frame di un'altra prova ignorati, nessuna risposta")

print("moduli UART: tutte le prove passate" if not fails else f"{fails} prove fallite")
sys.exit(1 if fails else 0)
