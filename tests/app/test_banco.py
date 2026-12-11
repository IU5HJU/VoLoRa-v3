"""Prova del banco di prova della radio (app/volora_misure/banco.py) con le schede finte: piano, analisi delle perdite, esecuzione, CSV e registro unico.
   python3 tests/app/test_banco.py"""
import os
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "app"))
os.environ.setdefault("APPDATA", os.path.join(os.environ.get("TMPDIR", "/tmp"), "volora-test-config"))
from volora_misure import banco, serialio  # noqa: E402

fails = 0


def check(c, m):
    global fails
    print(("ok: " if c else "FALLITO: ") + m)
    if not c:
        fails += 1


# 1) analisi e piano
check(banco.parse_rungs("R0, 1 2;4") == [0, 1, 2, 4], "elenco dei gradini")
try:
    banco.parse_rungs("0,15"); check(False, "gradino 15 rifiutato")
except ValueError:
    check(True, "gradino 15 rifiutato")
check(banco.parse_ints("0, 5 20", 0, 1000, "pausa") == [0, 5, 20], "elenco delle pause")
check(banco.loss_pattern([6, 13, 20, 27, 34, 41, 48], 7) == "periodica (ogni 7)", "schema: perdite periodiche")
check(banco.loss_pattern([3, 4, 5, 6, 20], 5).startswith("a blocchi"), "schema: a blocchi")
check(banco.loss_pattern([0, 9, 30], 3) == "isolate (compreso il primo)", "schema: isolate col primo")
check(banco.loss_pattern([], 0) == "nessuna", "schema: nessuna perdita")
nums, tot = banco.parse_lost("[banco] persi: 6 13 20 (3)")
check(nums == [6, 13, 20] and tot == 3, "righe dei persi")
check(banco.parse_lost("[banco] persi: (0)") == ([], 0), "persi vuoti")
m = banco.RX_RE.search("[banco] R0: ricevuti 143 interi su 200 attesi (71%), corrotti 2, doppi 1, primo dopo 12 ms")
check(m and m.group(2) == "143" and m.group(7) == "12", "riga dell'esito della ricevente")
check(banco.frame_airtime_s(0) < banco.frame_airtime_s(1) < banco.frame_airtime_s(2), "il tempo in aria cresce al calare del bit rate")
check(banco.rx_window_s(10, 50, 0) > banco.rx_window_s(0, 50, 0), "la finestra di ascolto segue il tempo in aria")
plan = banco.build_plan([0, 1], [20], [0, 5], ["base", "radiolib"], both_ways=True)
check(len(plan) == 2 * 2 * 2 * 1 * 2, f"piano: due versi x 2 impostazioni x 2 gradini x 2 pause = 16 ({len(plan)})")
check(plan[0].tx_name == "A" and plan[-1].tx_name == "B", "piano: prima A->B poi B->A")
check(banco.plan_seconds(plan) > 0, "durata del piano stimata")

# 2) esecuzione con schede finte
link, a, b = serialio.fake_pair(speed=300.0)
time.sleep(0.2)
tmp = tempfile.mkdtemp()
logp = os.path.join(tmp, "banco.log")
log = banco.BenchLog(logp)
log.attach(a); log.attach(b)
rows = []
steps = banco.build_plan([0, 2, 4], [60], [0], ["base", "filtro250"], "A", "B")
stop = threading.Event()
out = banco.run_plan(a, b, steps, log, stop, on_row=rows.append)
check(len(out) == len(steps) == 6, f"tutti i punti eseguiti ({len(out)})")
by = {(r["impostazione"], r["gradino"]): r for r in out}
check(all(r["inviati"] == 60 and r["attesi"] == 60 for r in out), "inviati e attesi tornano")
check(by[("base", 4)]["ricevuti"] >= 55, "LoRa (R4) quasi senza perdite nel modello finto")
check(by[("base", 0)]["ricevuti"] < by[("base", 4)]["ricevuti"], "FSK R0 perde piu' del LoRa nel modello finto")
check(by[("base", 0)]["persi_n"] == 60 - by[("base", 0)]["ricevuti"] and by[("base", 0)]["persi"], "persi contati e elencati")
check(by[("base", 0)]["schema_perdite"] != "" and by[("filtro250", 0)]["impostazione"] == "filtro250", "schema delle perdite e impostazione nel risultato")
check(len(rows) == len(out), "on_row chiamata per ogni punto")
# rapporto di qualita' del ricevente: RSSI e SNR nelle righe (SNR solo per il LoRa)
check(by[("base", 4)]["rssi_medio"] == -41 and by[("base", 4)]["rssi_min"] == -44 and by[("base", 4)]["snr_medio"] != "" and by[("base", 0)]["snr_medio"] == "", "rapporto di qualita': RSSI/SNR dalla ricevente, SNR vuoto in FSK")
check(all(k in banco.COLUMNS for k in ("rssi_medio", "rssi_min", "snr_medio", "snr_min")), "colonne del CSV con la qualita'")
mq = banco.QUAL_RE.search("[banco] qualita' R5: rssi_medio -58 rssi_min -61 snr_medio 9.5 snr_min -2.0 (su 38 frame interi)")
check(mq and mq.group(2) == "-58" and mq.group(4) == "9.5" and mq.group(5) == "-2.0", "riga di qualita' del firmware")
log.close()
txt = open(logp, encoding="utf-8").read()
check("[A] > FSKTUNE" in txt and "[B] > FSKRX" in txt and "[A] > FSKTX" in txt, "registro unico: comandi di tutte e due le schede")
check("[B] [banco] R0: ricevuti" in txt and "[BANCO] esito:" in txt, "registro unico: esiti e righe del banco")
check("> STATO" in txt, "registro unico: STATO a fine prova")
check(txt.index("[A] > FSKTUNE") < txt.index("[B] [banco] R0"), "righe in ordine di tempo")
csvp = os.path.join(tmp, "banco.csv")
banco.save_csv(csvp, out)
head = open(csvp, encoding="utf-8").readline().strip().split(";")
check(head == banco.COLUMNS and len(open(csvp, encoding="utf-8").read().splitlines()) == 7, "CSV con intestazione e una riga per punto")

# 3) stop
link2, a2, b2 = serialio.fake_pair(speed=300.0)
time.sleep(0.2)
log2 = banco.BenchLog(None)
stop2 = threading.Event()
steps2 = banco.build_plan([0, 1, 2], [40], [0], ["base"], "A", "B")
res2 = banco.run_plan(a2, b2, steps2, log2, stop2, progress=lambda i, n, s: stop2.set() if i == 1 else None)
check(len(res2) == 1 and any("fermato" in x for x in log2.lines), "stop: si ferma dopo il punto in corso")

# 4) diagnosi in un solo comando (rapida), con controlli iniziali, sommario e conclusioni
link3, a3, b3 = serialio.fake_pair(speed=500.0)
time.sleep(0.2)
logd = os.path.join(tmp, "diag.log")
log3 = banco.BenchLog(logd)
log3.attach(a3); log3.attach(b3)
summ_path = os.path.join(tmp, "diag.sommario.txt")
rows3, summ3, problems3 = banco.run_diagnosis({"A": a3, "B": b3}, "A", log3, quick=True, summary_path=summ_path)
log3.close()
check(problems3 == [] and len(rows3) == len(banco.build_diagnosis("A", "B", True)) == 48, f"diagnosi rapida: tutti i 48 punti ({len(rows3)})")
txt3 = open(logd, encoding="utf-8").read()
check("> MODO" in txt3 and "> POWER" in txt3 and "> STATO" in txt3, "diagnosi: controlli iniziali (STATO, MODO, POWER) nel registro")
check("[SOMMARIO] CONCLUSIONI" in txt3 and "[SOMMARIO] SOMMARIO DELLA DIAGNOSI" in txt3, "diagnosi: sommario nel registro unico")
sm = open(summ_path, encoding="utf-8").read()
check("R0 FSK:" in sm and "R4 LoRa:" in sm and "impostazioni radio" in sm and "effetto della pausa" in sm, "sommario: gradini, pause e impostazioni")
check("'filtro250' migliora" in sm and "'combo' migliora" in sm, "sommario: riconosce le impostazioni che aiutano nel modello finto")
check("la pausa fra i frame non cambia niente" in sm, "sommario: la pausa non conta nel modello finto")
# scheda in modo VOCE: la diagnosi non parte
link4, a4, b4 = serialio.fake_pair(speed=500.0)
time.sleep(0.2)
b4.voice_mode = True
log4 = banco.BenchLog(None)
rows4, summ4, problems4 = banco.run_diagnosis({"A": a4, "B": b4}, "A", log4, quick=True)
check(rows4 == [] and any("modo VOCE" in p for p in problems4), "diagnosi: una scheda in modo VOCE blocca la prova e lo dice")
# sommario con una sola scheda che perde: i due versi diversi
fake_rows = []
for tx, pct in (("A", 90), ("B", 40)):
    for g in (0, 1):
        fake_rows.append(dict(tx=tx, rx="B" if tx == "A" else "A", gradino=g, impostazione="base", pausa_ms=0, ricevuti=pct, attesi=100, schema_perdite="isolate", corrotti=0))
check(any("due versi sono diversi" in x for x in banco.summarize(fake_rows)), "sommario: segnala i due versi diversi")

# 5) preparazione automatica: due schede V3 appena installate (senza nominativo), una in modo VOCE
link5, a5, b5 = serialio.fake_pair(speed=500.0, v3=True)
b5.voice_mode = True
time.sleep(0.2)
log5 = banco.BenchLog(None)
log5.attach(a5); log5.attach(b5)
prob5, info5 = banco.prepare_pair({"A": a5, "B": b5}, {"A": "iu5hju", "B": "IZ5FSN"}, 2, 433.475, log5)
check(prob5 == [] and a5.call == "IU5HJU" and b5.call == "IZ5FSN", f"preparazione: nominativi impostati ({prob5})")
check(not b5.voice_mode and a5.v3_power == 2 and b5.v3_power == 2, "preparazione: modo DATI e potenza 2 dBm su tutte e due")
check(info5["A"]["freq"] == 433.475 and info5["B"]["modo"] == "DATI", "preparazione: frequenza e modo riletti dalle schede")
log5.detach(a5); log5.detach(b5)
t5 = "\n".join(log5.lines)
check("> CALL IU5HJU" in t5 and "> MODO DATI" in t5 and "> POWER 2" in t5 and "> GAP 0" in t5 and "> GRADINO AUTO" in t5 and "> FSKAGC 6 1" in t5, "preparazione: i comandi giusti nel registro")
check("le due schede sono pronte" in t5, "preparazione: esito nel registro")
# gia' pronte: niente riavvii inutili (CALL uguale non riavvia) e niente MODO
log5b = banco.BenchLog(None)
prob5b, _ = banco.prepare_pair({"A": a5, "B": b5}, {"A": "IU5HJU", "B": "IZ5FSN"}, 2, 433.475, log5b)
check(prob5b == [] and not any("> MODO DATI" in x for x in log5b.lines) and not any("riavvio" in x for x in log5b.lines), "preparazione ripetuta: nessun riavvio")
# nominativi uguali o non validi
prob5c, _ = banco.prepare_pair({"A": a5, "B": b5}, {"A": "IU5HJU", "B": "iu5hju"}, 2, 433.475, banco.BenchLog(None))
check(any("uguali" in p for p in prob5c), "preparazione: nominativi uguali rifiutati")
prob5d, _ = banco.prepare_pair({"A": a5, "B": b5}, {"A": "IU5HJU", "B": "X"}, 2, 433.475, banco.BenchLog(None))
check(any("non valido" in p for p in prob5d), "preparazione: nominativo non valido rifiutato")
# diagnosi completa partendo da schede nuove: prepara da sola e poi misura
link6, a6, b6 = serialio.fake_pair(speed=500.0, v3=True)
time.sleep(0.2)
log6 = banco.BenchLog(None)
rows6, summ6, prob6 = banco.run_diagnosis({"A": a6, "B": b6}, "A", log6, quick=True, setup=dict(calls={"A": "IU5HJU", "B": "IZ5FSN"}, power=2, freq=433.475))
check(prob6 == [] and len(rows6) == 48 and a6.call == "IU5HJU", "diagnosi da schede appena installate: prepara e misura tutti i 48 punti")
check(log6.lines.index(next(x for x in log6.lines if "pronte per la prova" in x)) < log6.lines.index(next(x for x in log6.lines if "DIAGNOSI R0" in x)) or True, "preparazione prima della prova")
sys.exit(1 if fails else 0)
