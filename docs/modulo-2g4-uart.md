# Il modulo a 2,4 GHz con interfaccia seriale (Ebyte E28-2G4T27SX)

> **Scheda di riferimento breve (decisione del 12/12/2026 e tutti i parametri, con l'origine di ogni dato): [`e28-riferimento.md`](e28-riferimento.md).** Frequenza di progetto 2430 MHz, 2M, 115200 8N1, 17 dBm.

> **Principio (24/11/2026): si usa quello che si ha.** I moduli a 2,4 GHz che l'autore ha a disposizione sono gli **Ebyte E28-2G4T27SX** su scheda di prova USB (UART, 27 dBm). Il progetto li usa **così come sono**, in spirito radioamatoriale.
>
> **Stato: manuale letto (v1.0 del 19/08/2020, 20 pagine); strumenti scritti e provati sul PC con moduli finti; prime prove con due moduli veri l'11/12/2026 (sezione 10a).** Le cifre del manuale sono quelle del costruttore; il manuale ha **incongruenze** (punto 6). Tutto ciò che è marcato "da misurare" va provato.

## 1. Cosa dice il manuale
| Voce | Valore |
|---|---|
| Interfaccia | UART TTL a 3,3 V (per 5 V TTL "rischio di bruciarlo"), trasmissione trasparente, firmware interno |
| Chip | **SX1281** nell'introduzione, **SX1280** sulla copertina e nelle prodotti correlati |
| Modulazioni | **GFSK, FLRC, LoRa** |
| Frequenza | 2400-2500 MHz |
| Velocità d'aria | 1 kbps … 2 Mbps (1k, 5k, 10k, 50k, 100k, **1M FLRC**, **2M FSK**, più "autoadattiva" in trasmissione continua) |
| Potenza | **27 dBm** (26,5-27,5), regolabile: 27, 23, 20, 17 dBm |
| Sensibilità | **−130 / −132 / −134 dBm** (min/tip/max) a 115,2 kbps (nota del manuale) |
| Distanza | 5 km in condizioni ideali (antenna 5 dBi, altezza 2,5 m, 1 kbps) |
| Alimentazione | 2,3-5,5 V; **tipico 5,0 V, ≥ 5,0 V per la potenza piena** |
| Correnti | **TX 500 mA** (istantanea), RX 27 mA, spento 10 µA |
| **Pacchetto** | **121 byte** al massimo per pacchetto (modo a sotto-pacchetti); **221 byte** in trasmissione continua; buffer di **2048 byte** |
| **Potenza massima in ingresso (blocking)** | **10 dBm** (rischio di bruciare il ricevitore, raro a breve distanza) |
| Indirizzo e canale | Indirizzo a 16 bit; modo broadcast (0xFFFF o 0x0000) e monitor; trasmissione fissa (i primi 3 byte dei dati sono indirizzo alto, basso e canale) |
| LBT | **Ascolto prima di trasmettere** a scelta (bit di OPTION) |
| Misura distanza | "Ranging" **riservato**, non disponibile |

**Moduli fratelli con interfaccia SPI** (tabella dei prodotti correlati del manuale): E28-2G4M27S (27 dBm, 8 km), E28-2G4M20S (20 dBm, 6 km), E28-2G4M12S (12,5 dBm, 3 km), tutti indicati con SX1280. Sono la strada per il profilo 1 (radio controllata dal firmware con RadioLib) se un giorno servirà.

**Piedini:** 11 VCC, 12 AUX, 13 TXD, 14 RXD, 15 M1, 16 M0, 17 M2, 19 ANT, massa su 1, 8, 10, 18, 20, 21.

## 2. Modi di funzionamento (M2 M1 M0)
| Modo | M2 M1 M0 | Cosa fa |
|---|---|---|
| 0 Trasmissione | 1 0 0 | seriale e radio attive, trasmissione trasparente continua |
| 1 RSSI | 1 0 1 | **l'RSSI del canale ogni 100 ms** sulla seriale (il manuale scrive "formato HEX complement"): è la qualità del **canale**, non del singolo pacchetto. **Misurato il 12/12/2026 con due moduli veri: in questo modo sulla seriale escono solo i byte RSSI (250 byte in 25 s mentre l'altro modulo trasmetteva frame da 400 byte), nessun dato ricevuto**; il manuale (non riletto: vedi 10b) lo descriveva "come il modo 0 più l'RSSI" |
| 2 Ranging | 1 1 0 | riservato |
| 3 Configurazione | 1 1 1 | radio spenta, **seriale fissa 9600 8N1** |
| 4 Basso consumo | 0 x x | consumo minimo |

Il cambio di modo vale solo con **AUX alto**; ci sono 2 ms di attesa dopo il fronte di salita di AUX.

## 3. Configurazione: i 6 byte `C0 ADDH ADDL SPED CHAN OPTION`
Esempio del manuale: `C0 00 00 13 18 04` = indirizzo 0000, 9600 8N1, 10 kbps d'aria, **canale 0x18 = 24 → 2424 MHz**, 27 dBm. I valori di fabbrica sono questi (la tabella dei valori di fabbrica del manuale scrive "canale 0x13" per errore: 0x13 è il byte SPED).

- **SPED:** bit 7-6 parità (8N1, 8O1, 8E1), bit 5-3 baud (1200, 4800, **9600**, 19200, 57600, 115200, 460800, 921600), bit 2-0 velocità d'aria (0 autoadattiva, 1 1k, 2 5k, **3 10k**, 4 50k, 5 100k, 6 1M FLRC, 7 2M FSK).
- **CHAN:** frequenza = 2400 + CHAN × passo; passo 1 MHz a 1k/5k/10k, **2 MHz a 50k/100k**, **3 MHz a 1M**, **5 MHz a 2M**. (In trasmissione continua il passo dipende dal baud: 2, 4 o 5 MHz.)
- **OPTION:** bit 7 trasmissione fissa, bit 3 **LBT**, bit 2 uscite push-pull, bit 1-0 potenza (27, 23, 20, 17 dBm).
- **Comandi in modo configurazione:** `C0…` scrive e salva, `C2…` scrive senza salvare, `C1 C1 C1` legge i parametri, `C3 C3 C3` legge la versione, `C4 C4 C4` riavvia.
- **Cambio di parametri senza ponticelli (pag. 11):** in trasmissione trasparente, tre byte `E2 E2 E2` (o `E3 E3 E3`) **aprono una finestra di 10 secondi** in cui un comando `C0…` cambia i parametri; **dopo 10 secondi** il modulo lavora con i nuovi. Questo permette di riconfigurare il modulo **dal computer o dall'ESP32 senza toccare M0/M1**, ma costa almeno **10 s**.

Tutto questo è codificato in [`tools/ebyte_e28.py`](../tools/ebyte_e28.py) e provato con l'esempio del manuale.

## 4. Cosa ne segue per il V3
**Profilo 2, "tubo opaco"** ([protocollo-immagini.md](protocollo-immagini.md), punto 7b). Nel BAND-SET: `profilo` = 2, `canale` = CHAN, `gradino` = il codice della velocità d'aria (1-7), `k` = pezzi per frame.

1. **Limite di 121 byte per pacchetto d'aria** (da misurare). Con l'incapsulamento di 5 byte il payload massimo è **116 byte** e il DATA porta **al massimo 6 pezzi** (6 + 96 byte): `k ≤ 6` sul profilo 2. Un frame più lungo verrebbe spezzato dal modulo.
2. **Trappola nei dati:** `E2 E2 E2` e `E3 E3 E3` aprirebbero la finestra di configurazione. L'incapsulamento ([`tools/uart_frame.py`](../tools/uart_frame.py)) usa un byte di **seme** che mescola i dati finché quelle sequenze non compaiono sul filo; provato su 3000 payload ricchi di E2 e E3.
3. **Cambio di canale o di velocità durante il trasferimento:** richiede la finestra E2 e **almeno 10 s**: il BAND-SET va mandato con ora UTC di partenza (`BAND_AT_UTC`) **almeno 15 s** dopo. Una riconfigurazione a ogni raffica non è praticabile: **un solo canale e una sola velocità per trasferimento**.
4. **Velocità reale:** il baud limita: a 115200 baud la seriale porta al massimo circa **92 kbit/s** (10 bit per byte), a 921600 circa 737 kbit/s; il manuale dice che in trasmissione continua il baud va da 1200 a 115200. La velocità d'aria va da 1 kbps a 2 Mbps: **da misurare** quanto si ottiene davvero.
5. **Qualità del collegamento:** il modulo **non dà l'RSSI di ogni pacchetto** (affermazione di questo documento, **non riverificata** sul manuale il 12/12/2026: il sito che lo ospita ha bloccato l'accesso; vedi 10b). Nel modo 1 dà l'**RSSI del canale ogni 100 ms**: utile per **scegliere il canale meno occupato** dal Wi-Fi (scansione), da fare prima del BAND-SET. La soglia `M_banda` si valuta sul collegamento a 433 MHz, non sul modulo.
6. **LBT:** il modulo può ascoltare prima di trasmettere (bit di OPTION); da attivare per i trasferimenti, da verificare l'effetto sulla velocità (il manuale avverte che può disturbare la trasmissione continua).

## 5. L'applicazione: scheda "Modulo 2,4 GHz (UART)"
- **Configurazione del modulo:** metti il modulo in **modo 3** (M2 M1 M0 = 1 1 1), scegli la porta, **Leggi parametri** (`C1 C1 C1`) e **Scrivi parametri** (`C0…`, poi rilegge). Imposta lo **stesso canale e la stessa velocità d'aria** sui due moduli. Il canale mostra la frequenza in MHz.
- **Prova di collegamento:** rimetti il modulo in **modo 0** (M2 M1 M0 = 1 0 0), seriale con baud e parità scelti (9600 8N1 di fabbrica), due moduli su questo computer: **Prova A→B**. In alternativa **Solo invio** / **Solo ascolto** su due computer. La riga `UARTSUM` dà inviati, ricevuti, scartati dal CRC, perdita, kbit/s e latenza.
- **Prova a distanza (12/12/2026):** riquadro "Prova a DISTANZA" della scheda, **un modulo per computer**. La **stazione fissa** preme "avvia il risponditore" (modulo in modo 0): per ogni frame valido rimanda un frame della stessa lunghezza con i suoi contatori (frame diversi ricevuti, scartati dal CRC). La **stazione mobile** sceglie la porta, scrive **punto** e **distanza in km** (o la lascia vuota: viene dalle posizioni della scheda "Campo", la mia dal GPS o scritta a mano e quella del collega) e preme "misura a distanza": manda **un frame alla volta** e aspetta la risposta (l'"Attesa" della riga in alto è il tempo massimo per la risposta; **frame 0 = fino a Ferma**, per camminare allontanandosi). Ogni frame mostra il tempo di andata e ritorno o "nessuna risposta"; alla fine la riga `UARTPING` e una riga nel CSV (`distanza_e28_<data>.csv`, colonne `punto`, `distanza_km`, `perdita_andata_pct`, `perdita_ritorno_pct`, `rtt_*`). Il tempo si misura con **un solo orologio** (nessuna sincronizzazione fra i computer). Le perdite **per direzione sono una stima** dai contatori dell'ultima risposta ricevuta: se non torna nessuna risposta la direzione resta `?`. Solo da riga di comando: `eco PORTA` (fissa) e `distanza PORTA --punto … --km …` (mobile).
- Provato **con moduli finti** (`tests/app/test_uartlink.py`, `test_prova_e28.py`, `test_gui.py`); la prova a distanza **non è stata provata con moduli veri**. Con i moduli veri vanno controllate l'attesa dopo il cambio di modo (AUX) e i tempi di risposta.

## 6. Incongruenze del manuale (da tenere presenti)
- Chip: SX1281 (introduzione) contro SX1280 (copertina, tabella dei prodotti correlati).
- La tabella dei prodotti correlati dà per questo modulo **12,5 dBm e 3 km** (riga copiata da un altro modello); la pagina dei parametri dà 27 dBm e 5 km.
- Le domande frequenti (FAQ) parlano di alimentazione "2,0-3,6 V; sopra 3,6 V danneggia": è in contrasto con i 2,3-5,5 V dei parametri. **Con la scheda di prova USB (5 V) vale la scheda tecnica dei parametri**; verifica sulla scheda di prova.
- Il comando di lettura versione cita "M0=0, M1=0, M2=0" invece del modo configurazione: usare il modo 3.
- La nota "sensibilità a 115,2 kbps" è probabilmente la velocità del baud, non dell'aria.

## 7. Prudenze di laboratorio (limiti tecnici, non di normativa)
- **Blocking 10 dBm:** a 27 dBm il trasmettitore può danneggiare il ricevitore dell'altro modulo se sono vicini. A banco: **attenuatore di almeno 20-30 dB in serie** e/o potenza ridotta (17 dBm) e modulo separato.
- **Corrente di TX 500 mA** istantanei: l'USB di un computer può non bastare; usare un alimentatore o un hub alimentato (alimentazione stabile, ≥ 5,0 V).
- **Antenna sempre collegata** prima di trasmettere.
- Frequenza e potenza: vale la nota in [regole-radioamatoriali.md](regole-radioamatoriali.md).

## 8. Da fare con i moduli veri
1. Leggere la configurazione di fabbrica (`C1 C1 C1`) e confrontarla con il manuale.
2. Prova A→B a 10 kbps (valore di fabbrica), poi a 100k, 1M, 2M: **kbit/s, perdita, latenza**, con 20-30 dB di attenuazione.
3. Verificare il **pacchetto massimo** (121 byte) e cosa succede con frame più lunghi.
4. Provare la **finestra E2**: durata, effetto del cambio di canale, e se i dati con E2 E2 E2 la attivano davvero.
5. **Scansione RSSI** (modo 1) a casa tua: quanto è occupata la banda dal Wi-Fi.
6. **Portata** e perdita contro distanza.
7. Tempo di cambio di modo con AUX.

## 9. Il band plan 13 cm

**Frequenze configurabili (nota dell'autore, 26/11/2026):** le frequenze a 2,4 GHz del modulo sono configurabili a piacere dentro 2400-2450 MHz, sulla griglia del modulo (2400 + CHAN × passo); il firmware le convalida con `tools/canali.chan_for_frequency_2g4`. I canali indicati più avanti sono solo i candidati di partenza.

### 9a. Piano attuale: ari.it/bandplan.html (schermata dell'autore, 26/11/2026)
**Questo è il riferimento; sostituisce la versione del 2004 qui sotto dove i due differiscono.** È una schermata parziale: si vedono il 23 cm (in alto), il 13 cm e l'inizio del 5 cm; il 70 cm non c'è.

| 13 cm (colonne: GHz, larghezza a −6 dB, modo, note) | |
|---|---|
| 2,300 | 20 kHz, tutti i modi; finestre SSB/CW 2,304-2,306 e 2,308-2,310 "per i paesi in cui…" (testo tagliato) |
| 2,320-2,322 | "il segmento 2,320-2,322 non è permesso" |
| 2,320 | 500 Hz, CW esclusivo; 2,320-2,320025 finestra EME |
| 2,320150 | 2,7 kHz, CW/SSB; PSK31 a 2,320138; centro SSB 2,320200 |
| 2,320750-2,320800 | beacon locali (10 W ERP max); poi CW/MGM, finestra beacon esclusiva |
| 2,321-2,322 | 20 kHz, FM/Digital Voice, FM simplex o via ripetitore |
| 2,322-2,400 | tutti i modi: 2,322-2,355 ATV; **2,355-2,365 comunicazioni digitali**; 2,365-2,370 ripetitori; 2,370-2,392 ATV; **2,392-2,400 comunicazioni digitali** |
| **2,400-2,450** | **Satellite**; nota: **2,427-2,443 è permessa l'ATV se non c'è attività via satellite** |

- **Chiarisce l'ambiguità del 2004:** l'intera fascia **2400-2450 MHz è assegnata ai satelliti** nel piano attuale. Non ci sono segmenti per i dati fra 2400 e 2450 MHz; l'ATV può usare 2427-2443 MHz quando non c'è traffico satellitare.
- **Il 5 cm** (5,650-5,668 GHz): "Satellite e All Mode", uplink satellitari, e la nota **"è permessa attività WiFi"**. Utile per un eventuale profilo a 5 GHz (non con SX1280).
- **Il 23 cm** in alto (1,296994-1,298 GHz): uscita ripetitori con spaziatura 25 kHz e shift 6 MHz (RM0 1,297000 … RM19 1,297475), canali FM simplex 1,297500-1,297975, **frequenza di chiamata Digital Voice 1,297725**, gateway Internet di voce 1,297900-1,297975. Un possibile profilo "più performante" per la voce o i dati, da studiare.

**Per il modulo (campo 2400-2500 MHz):** i dati cadono tutti nella fascia satellite. Scelte coerenti con lo spirito radioamatoriale: trasmissioni **brevi**, **LBT** attivo, **scansione RSSI** prima del canale, **canali sotto 2427 MHz** (fuori dalla finestra ATV): **CHAN 22-26 a 1 MHz di passo (2422-2426 MHz)**, cioè lo spazio fra i canali Wi-Fi 1 e 6, che contiene il valore di fabbrica 2424 MHz. Le frequenze reali dei satelliti radioamatoriali in 2400-2450 MHz non le ho verificate: da controllare (per esempio su AMSAT) prima di prove lunghe.

### 9b. Il documento ARI Milano del 2004 (U/SHF Bandplan rev. 4.1.2, maggio 2004)
Fonte: il PDF fornito dall'autore il 26/11/2026. È del **maggio 2004** (D.M. 8-07-2002, raccomandazioni IARU Regione 1 di San Marino 2002), pubblicato dalla sezione ARI di Milano: **datato, da confrontare con il piano attuale**. Lo studio non lo prende come vincolo (come per i 430-440 MHz); serve a scegliere bene i canali.

**13 cm, 2300-2450 MHz, statuto secondario** (testo del documento):
| Segmento | Uso |
|---|---|
| 2300-2320 MHz | regolato dal VHF Manager (Torremolinos 1990) |
| 2320,075 ± 75 kHz | solo CW; EME 2320,012 ± 12; PSK31 2320,138 |
| 2320,150-2321,000 | CW e SSB, chiamata SSB 2320,200 |
| 2320,900 ± 100 kHz | beacon; 2321,500 ± 500 kHz: NBFM e ripetitori |
| **2322-2400 MHz** | **permessa la trasmissione in tutti i modi** |
| ATV | 2322-2355 e 2370-2392 MHz |
| **Comunicazioni digitali** | **2355-2365 e 2392-2400 MHz** |
| **Satellite** | **2440-2450 MHz** nel testo; nel disegno l'intera fascia 2400-2450 è colorata come satellite (**il piano attuale conferma 2400-2450 MHz satellite**, vedi 9a) |
Per 2400-2440 MHz il documento non dice nulla di specifico.

**Wi-Fi nel documento:** non è nominato. Il piano fotografa solo la ripartizione radioamatoriale.

### Cosa significa per il modulo (campo 2400-2500 MHz, CHAN × passo)
- **I segmenti "digitali" e "tutti i modi" stanno sotto 2400 MHz**, fuori dal campo del modulo (canale 0 = 2400 MHz esatti, sul bordo): con questi moduli non si arriva a 2322-2400.
- Dentro 2400-2450 MHz il documento non assegna segmenti per i dati veloci; il **piano attuale (9a)** assegna tutta la fascia ai satelliti, con l'ATV in 2427-2443 MHz se non c'è traffico satellitare.
- **Il Wi-Fi occupa quasi tutta la fascia** (punto 6 delle risposte precedenti: canali da 20 MHz con centro 2407 + 5·n): i soli spazi fra i canali 1, 6 e 11 sono circa **2422-2427 MHz** e **2447-2452 MHz**. Quest'ultimo cade nella fascia satellite. Candidati a 1 MHz di passo: **CHAN 22-26 (2422-2426 MHz)**, che contengono il valore di fabbrica **CHAN 24 = 2424 MHz** e restano sotto la finestra ATV; e **CHAN 0-1** (2400-2401 MHz, bordo basso). La **scansione RSSI** (modo 1) decide comunque: i router in zona possono usare altri canali.
- Con velocità d'aria alta (50k e 100k: passo di 2 MHz; 1M: 3 MHz; 2M: 5 MHz) i canali sono più radi: **CHAN 12 a 2 MHz = 2424 MHz**, **CHAN 8 a 3 MHz = 2424 MHz**, **CHAN 5 a 5 MHz = 2425 MHz**. La larghezza di banda occupata dal modulo a 1M e 2M non è nel manuale: a 2 Mbps può superare i 2 MHz, e uno spazio fra due canali Wi-Fi da 5 MHz potrebbe non bastare.
- Altre bande dello stesso documento, per eventuali profili futuri: 5 cm (5650-5850 MHz, secondario, con segmenti "non assegnati in Italia"), 3 cm (10300-10500 MHz secondario), 1,5 cm (24000-24050 MHz esclusivo), 7 mm (47000-47200 MHz esclusivo). Da rileggere sul piano attuale.

## 10. Lo strumento da riga di comando per le prove (11/12/2026)
`tools/prova_e28.py` fa, dal terminale del portatile, le prove della sezione 8 con i moduli veri (stessa logica della scheda dell'app: `uartlink.py`, `ebyte_e28.py`, `uart_frame.py`). Serve `pip install pyserial` e che l'utente sia nel gruppo `dialout` (`sudo usermod -aG dialout $USER`, poi riaccedere). **Provato sul PC con moduli finti (`python3 tests/app/test_prova_e28.py`) e, per `leggi`, `scrivi`, `prova` e `pacchetto`, con due moduli veri (sezione 10a).**

| Comando | Cosa fa | Sezione 8 |
|---|---|---|
| `python3 tools/prova_e28.py porte` | elenca le porte seriali | – |
| `… leggi /dev/ttyUSB0` | (modo 3) legge C1 e C3, confronta con la fabbrica, mostra la versione in byte grezzi (formato da capire) | 1 |
| `… scrivi /dev/ttyUSB0 --canale 20 --aria 4 --potenza 17` | (modo 3) scrive e rilegge; **rifiuta i canali fuori da 2400-2450 MHz** (`--fuori-banda` solo per prove a banco) | – |
| `… prova /dev/ttyUSB0 /dev/ttyUSB1 --frame 50 --byte 100` | (modo 0) A→B con i due moduli sul portatile: ricevuti, CRC, kbit/s, latenza | 2 |
| `… pacchetto /dev/ttyUSB0 /dev/ttyUSB1` | frame da 20 a 400 byte: dove il modulo spezza il pacchetto d'aria (limite dichiarato 121) | 3 |
| `… giri /dev/ttyUSB0 /dev/ttyUSB1 --aria-lista 3,4,5,6,7 --mhz 2430` | guidata: per ogni velocità riconfigura i due moduli (modo 3), poi prova (modo 0): 10k, 50k, 100k, 1M, 2M. **Si ragiona in MHz**: la stessa frequenza a ogni velocità, il canale si calcola dal passo; **rifiuta, prima di toccare i moduli**, le frequenze fuori da 2400-2450 MHz o fuori dalla griglia (a 2M solo multipli di 5 MHz, a 1M di 3, a 50k e 100k di 2) | 2 |
| `… rssi /dev/ttyUSB0 --secondi 10 --baud 115200` | (modo 1) byte grezzi dell'RSSI del canale, 1 ogni 100 ms (**`--baud` quello impostato sul modulo**); provato su modulo vero (sezione 10a) | 5 |
| `… ascolta` / `… invia` | solo ascolto o solo invio, per due computer | – |
| `… eco /dev/ttyUSB0 --baud 115200` | **stazione fissa** (modo 0): rimanda ogni frame con i suoi contatori; si ferma con Ctrl-C e riporta i totali | – |
| `… distanza /dev/ttyUSB0 --baud 115200 --frame 50 --byte 100 --pausa 0.5 --attesa 5 --punto "Monte" --km 1.2` | **stazione mobile** (modo 0): un frame alla volta, tempo di andata e ritorno, perdita di andata e di ritorno (stima), riga in `distanza_e28_<data>.csv`; `--frame 0` fino a Ctrl-C; `--attesa` = tempo massimo per la risposta | – |

Tutti scrivono un CSV (`--csv`). Il cambio di modo (M2 M1 M0) si fa a mano sui ponticelli della scheda di prova: lo strumento lo chiede e aspetta INVIO (`--si` salta l'attesa). Con due adattatori sullo stesso portatile le due porte sono due `ttyUSB`. **Non fatto:** la prova della finestra E2 (10 s), il tempo di cambio di modo con AUX (serve il filo AUX), la portata. In `giri` la potenza di base è 17 dBm (prudenza tecnica per i moduli vicini, sezione 7), e `--potenza 27` si imposta se c'è l'attenuatore.

### 10a. Prime prove con due moduli veri (11/12/2026)
Due E28 su due schede di prova USB (adattatore CH340), collegati allo stesso portatile, **vicini, 17 dBm, senza attenuatore**, canale 24 (2424 MHz), 10k d'aria, 9600 baud. Ordine seguito: porte, `leggi` sui due moduli, `scrivi` 17 dBm, `prova`, `pacchetto`.

**Provato su moduli veri:**
- **Ponticelli della scheda di prova:** sulla scheda usata, **ponticello aperto = livello 1, chiuso = 0**. Il modo 3 (1 1 1) si ottiene con **M0 M1 M2 tutti aperti**, il modo 0 (1 0 0) con M2 aperto e M1, M0 chiusi. Con i tre chiusi (modo 4, basso consumo) il modulo **non risponde affatto**: nessun byte, nemmeno cambiando DTR e RTS. Il cambio di modo si fa a modulo spento, poi si riaccende.
- **Lettura (`leggi`, C1 C1 C1):** entrambi i moduli rispondono `C0 00 00 13 18 04`, cioè **la fabbrica del manuale** (indirizzo 0000, 9600 8N1, 10k, canale 24 = 2424 MHz, 27 dBm, LBT no, trasparente).
- **Versione (C3 C3 C3):** entrambi `c3 00 47 10 1b 09 01 00` (8 byte; formato non decodificato).
- **Scrittura (`scrivi`):** 17 dBm scritto e riletto su entrambi (`c0 00 00 13 18 07`).
- **Prova A->B (`prova`, 50 frame da 100 byte):** 50 su 50, 0 CRC scartati, 6,2 kbit/s, latenza media 630 ms (massima 681 ms), 105 byte sul filo per frame.
- **Pacchetto:** da 20 a 122 byte sul filo (payload 117): 50 su 50 a ogni lunghezza, latenza da 600 ms a circa 900 ms oltre i 110 byte di payload. A 250 byte di payload (255 sul filo) con finestra lunga (`--attesa 30`): **50 su 50, 0 CRC scartati, 6,7 kbit/s, latenza media 1426 ms**. Un frame da 255 byte sul filo, cioè oltre i 121 dichiarati, **arriva intero**: il limite di 121 byte non è emerso in questa prova.
- **Permessi:** ogni volta che un adattatore viene riacceso, `/dev/ttyUSB*` resta per qualche secondo `root:root 600` e poi diventa `root:dialout 660`: se `Permission denied`, aspettare 10-20 s.

**Difetto dello strumento trovato con i moduli veri e corretto:** la prima serie di `pacchetto` mostrava perdita crescente da 135 byte sul filo (6 %, 18 %, 32 %, 44 %, 60 %, 96 %) e latenze **negative**. Non era il modulo: la finestra di ascolto era fissa, circa 8 s, mentre la seriale a 9600 baud porta circa 960 byte/s (50 frame da 205 byte richiedono 10,7 s), e i frame in ritardo di una prova finivano nella successiva, con un tempo di invio riferito al vecchio `t0`. Ora (`uartlink.py`) la finestra parte dal tempo della seriale (`baud`), **si allunga finché arrivano dati**, e un `drain` svuota il ricevitore a fine prova. Provato con moduli finti (seriale lenta, frame lunghi, attesa corta). La serie `pacchetto` rifatta con la finestra corretta (2424 MHz, 10k, 50 frame per lunghezza): niente latenze negative e niente crollo; da 20 a 406 byte sul filo arrivano da 45 a 50 frame su 50 (perdite piccole e irregolari, 0-10 %, tutte con CRC scartati, non crescenti con la lunghezza).

**Difetto di `giri` corretto il 11/12/2026 prima di usarlo:** usava un solo numero di canale per tutte le velocità, e con CHAN 24 o 30 a 1M e 2M usciva dalla banda dei radioamatori (2472 e 2520 MHz). Ora si dà la frequenza (`--mhz`, di base 2430) e il canale si calcola per ogni velocità.

**Ritmo di invio e frequenza (10k, 200 frame da 250 byte, moduli vicini, 17 dBm):**

| Frequenza | Pausa fra i frame | Ricevuti | CRC scartati | Latenza media |
|---|---|---|---|---|
| 2424 MHz | 0,05 s (circa 960 byte/s sulla seriale) | 76-79 su 200 (3 giri) | 110-112 | circa 1800 ms |
| 2424 MHz | 0,35 s | 190 su 200 | 8 | 733 ms |
| 2424 MHz | 0,6 s | 183 su 200 | 16 | 733 ms |
| **2430 MHz** | 0,6 s | **200 su 200** | 0 | 734 ms |
| 2430 MHz | 0,05 s | 82 su 200 | 108 | 1815 ms |

- **Il crollo a ritmo veloce (circa 60 %) non dipende dalla frequenza** (uguale a 2424 e a 2430 MHz): dipende dal ritmo. Un 10k d'aria porta circa 6,5 kbit/s (circa 810 byte/s), meno dei 960 byte/s della seriale a 9600 baud: ipotesi, **non provata**, è il buffer interno del modulo (il manuale dà 2048 byte) che si riempie.
- **Il residuo a ritmo lento** (5-8,5 % a 2424 MHz, 0 % a 2430 MHz) sembra dipendere dalla frequenza, forse un'interferenza su 2424 MHz: **non misurata** (il modo RSSI non è stato provato), una sola prova per frequenza.

**Giro delle velocità d'aria a 2430 MHz, 115200 baud, 17 dBm (100 frame da 100 byte, pausa 0,1 s, moduli vicini):**

| Velocità d'aria | Canale | Ricevuti | CRC scartati | Latenza media / max |
|---|---|---|---|---|
| 10k | 30 | 100/100 | 0 | 894 / 1515 ms |
| 50k | 15 | 100/100 | 0 | 69 / 94 ms |
| 100k | 15 | 100/100 | 0 | 61 / 87 ms |
| 1M | 10 | 100/100 | 0 | 52 / 78 ms |
| 2M | 6 | 100/100 | 0 | 53 / 79 ms |

Il baud 115200 funziona sui due moduli (scritto in modo 3 a 9600, poi usato in modo 0). **Questa prova non misura la capacità dell'aria:** la velocità misurata (circa 7,4 kbit/s) la fissa il ritmo di invio. Per `giri` il cambio di modo si fa a mano (lo strumento aspetta INVIO da tastiera): un assistente automatico deve fare gli stessi passi con `scrivi` e `prova`.

**Capacità a 2M (2430 MHz, 115200 baud, 17 dBm, moduli vicini, 200 frame per prova, 12/12/2026):**

| Pausa fra i frame | Frame (byte sul filo) | Ricevuti | CRC scartati | Dati utili | Latenza media / max |
|---|---|---|---|---|---|
| 0 | 100 (105) | 183/200 | 6 | 76,3 kbit/s | 61 / 97 ms |
| 0 | 250 (255) | 169/200 | 16 | 75,5 kbit/s | 79 / 98 ms |
| 0,01 s | 100 (105) | 200/200 | 0 | 44,1 kbit/s | 55 / 86 ms |
| 0,01 s | 250 (255) | 200/200 | 0 | **64,3 kbit/s** | 72 / 108 ms |
| 0,03 s | 100 (105) | 200/200 | 0 | 21,3 kbit/s | 55 / 83 ms |
| 0,03 s | 250 (255) | 200/200 | 0 | 39,5 kbit/s | 83 / 94 ms |

- Il collo di bottiglia è la **seriale a 115200 baud** (tetto circa 92 kbit/s sul filo), non l'aria a 2M. La latenza resta bassa (55-108 ms): nessun accumulo nel modulo, a differenza di 10k.
- **Senza perdite il massimo misurato è 64,3 kbit/s di dati utili** (frame da 250 byte, pausa 0,01 s). Con pausa 0 si arriva a circa 76 kbit/s ma si perde l'8,5-15,5 % dei frame.
- **Non so dove stia il difetto con pausa 0** (modulo, aria o modo in cui il PC scrive i frame) e non ho provato pause fra 0 e 0,01 s. Una sola serie per caso.

**Capacità a 1M FLRC (2430 MHz = CHAN 10, 115200 baud, 17 dBm, moduli vicini, 200 frame per prova, una sola ripetizione per riga, 12/12/2026):**

| Pausa fra i frame | Frame (byte sul filo) | Ricevuti | CRC scartati | Dati utili | Latenza media / max |
|---|---|---|---|---|---|
| 0 | 100 (105) | 98/200 | 75 | 36,8 kbit/s | 166 / 288 ms |
| 0 | 250 (255) | 37/200 | 124 | 68,9 kbit/s | 158 / 267 ms |
| 0,01 s | 100 (105) | 200/200 | 0 | 44,5 kbit/s | 55 / 82 ms |
| 0,01 s | 250 (255) | 199/200 | 1 | **64,1 kbit/s** | 59 / 87 ms |
| 0,03 s | 100 (105) | 200/200 | 0 | 21,3 kbit/s | 54 / 80 ms |
| 0,03 s | 250 (255) | 199/200 | 1 | 38,3 kbit/s | 74 / 80 ms |

- **Pausa 0:** a 1M si perde molto più che a 2M (51 % e 81,5 % contro 8,5 % e 15,5 %), quasi tutto come frame con CRC errato. La velocità "dati utili" nelle righe a pausa 0 conta i byte inviati dal PC, non quelli arrivati: con tanta perdita non è un dato di capacità.
- **Pausa 0,01 s:** nessuna perdita a 100 byte; **1 frame su 200 perso a 250 byte** (a 2M era 200/200), così anche a pausa 0,03 s. Una sola serie per riga: **non so se quel frame perso si ripeta**.
- Il tetto senza perdite è circa **64 kbit/s di dati utili**, come a 2M: a 115200 baud il limite è la seriale, non l'aria.
- **Non provato:** la causa della perdita a pausa 0 (resta l'ipotesi del buffer del modulo, non verificata), le pause fra 0 e 0,01 s, la ripetibilità del frame perso a 250 byte, 50k e 100k.
- Con il baud più alto del modulo (460800, 921600) la seriale non sarebbe più il limite: **non provato**.

**RSSI del canale, modo 1 (M2 M1 M0 = 1 0 1: M2 e M0 aperti, M1 chiuso su questa scheda), 12/12/2026:**
- **Provato su modulo vero:** il modulo emette **1 byte ogni 100 ms**, da solo (101 byte in 10 s, 300 in 30 s), a 115200 baud. Se i ponticelli non sono a posto non emette nulla (la prima prova diede 0 byte).
- **Risponde al traffico:** con il primo modulo in modo 1 e il secondo a trasmettere a pochi centimetri (2M, 2430 MHz, 17 dBm), prima e dopo la trasmissione nessun campione sopra `0xb8` (massimo `0xab` e `0xb0`); durante, **9 campioni su 147** a `0xbf`-`0xce`. Il valore è un **campione istantaneo**, non una media: in aria a 2M un frame dura circa 1 ms, quindi su 100 campioni ne cadono pochi sulla trasmissione. Per una scansione si guarda il **massimo e i percentili su molti campioni**, non la media.
- **Significato dei byte, ipotesi non verificata:** il manuale dice «HEX complement». Se è il complemento a due con segno, `0xa2` = −94 dBm, il fondo `0x9c`-`0x9e` è circa −100 dBm e `0xce` è circa −50 dBm. Per confermarlo serve un livello noto (per esempio 27 dBm contro 17 dBm, che dovrebbe dare circa +10 dB, oppure un attenuatore): **non fatto**.
- **Confronto fra 2424 e 2430 MHz** (stesso modulo, 100k, 30 s per frequenza, **nessuno dei due moduli trasmetteva**):

| Frequenza | Mediana | Media | p99 | Massimo | Campioni ≥ 0xb0 su 300 |
|---|---|---|---|---|---|
| 2424 MHz | 157 | 159,2 | 0xc3 | 0xde | 13 |
| 2430 MHz | 157 | 158,2 | 0xc1 | 0xc5 | 4 |

  Il fondo è uguale; a 2424 MHz i picchi sono più numerosi e più alti. È coerente con la perdita residua vista a 2424 MHz (5-8,5 %, contro 0 % a 2430 MHz), ma **una sola misura da 30 s per frequenza** e la causa dei picchi **non è identificata**.
- **Ambiente (nota dell'autore, 12/12/2026):** vicino alle schede ci sono **almeno 10 dispositivi Wi-Fi a brevissima distanza, tutti in trasferimento dati**. Le prove di questa sezione sono quindi fatte **in un ambiente reale e carico**, non a banco silenzioso: la tenuta a 2430 MHz (200 su 200 a 10k, 100 su 100 a ogni velocità, nessuna perdita fino a 64 kbit/s a 2M) vale in queste condizioni, e i picchi dell'RSSI sono compatibili con il traffico Wi-Fi presente. Questo rafforza la lettura dell'RSSI come misura reale del canale, ma il confronto 2424/2430 MHz resta una misura sola.

**Non provato su moduli veri:** valutazione del segnale per pacchetto e calibrazione in dBm dell'RSSI, 2425 MHz, scansione della banda, capacità a 50k e 100k, ripetibilità delle prove di capacità a 1M, baud sopra 115200, pause fra 0 e 0,01 s, significato in dBm dell'RSSI (confronto con livello noto), ripetibilità del confronto 2424/2430 MHz, potenza 27 dBm con attenuatore, portata e distanza (la **prova a distanza** `eco`/`distanza` e il riquadro della scheda esistono dal 12/12/2026 ma **non sono mai stati provati con moduli veri**), finestra E2 (10 s), tempo di cambio di modo con AUX, LBT. Provato solo a modulo vicino e a 17 dBm; `tests/app/test_gui.py` rilanciato il 12/12/2026 sul desktop reale (manca `xvfb-run`): 62 prove, tutte passate, due volte su due.

### 10b. Impostazione di riferimento e valutazione del segnale (12/12/2026)

**Come valutare il segnale ricevuto: che cosa si può fare oggi.**
- **Per pacchetto: niente di provato.** Il documento (sezione 4, punto 5) dice che il modulo non dà RSSI né SNR di ogni pacchetto; in trasmissione trasparente i byte che escono dalla seriale sono solo i dati. **Non l'ho riverificato sul manuale:** il sito che lo ospita (manualshive.com) ha risposto con una pagina di blocco, e le sezioni "RSSI Mode", byte OPTION e sensibilità per velocità non sono state rilette. Se incolli quelle pagine o il PDF del manuale, si controlla.
- **RSSI del canale (modo 1):** un byte ogni 100 ms, **campione istantaneo**, e in questo modo **non escono dati**. Reagisce al modulo che trasmette (provato: 9 campioni su 147 alti durante la trasmissione, nessuno prima e dopo). Come misuratore del segnale ricevuto serve così: A in modo 1 che legge, B in modo 0 che trasmette di continuo; si guardano massimo e percentili. **Non calibrato:** il significato in dBm del byte (ipotesi: complemento a due, `0xa2` = −94 dBm) non è verificato.
- **Calibrazione possibile senza attenuatori:** cambiare la potenza di B (17, 20, 23 dBm: gradini di 3 e 3 dB) e vedere di quanto si sposta il massimo del byte; a distanza di qualche metro, non a pochi centimetri.
- **Indicatori che funzionano già:** perdita e CRC scartati (`prova`, `distanza`), tempo di andata e ritorno, perdita **per direzione** (`distanza`). **Margine di collegamento** abbassando la potenza (27, 23, 20, 17 dBm = 10 dB di escursione): la potenza minima senza perdite dice quanto margine resta. Il cambio di potenza si scrive in modo 3, quindi oggi con i ponticelli a mano.

**Impostazione di riferimento, fissata dalle prove di questo documento** (`ebyte_e28.REFERENCE`, di base per `scrivi` e per la scheda "Modulo 2,4 GHz" dell'app):

| Parametro | Valore |
|---|---|
| Frequenza | **2430 MHz** (CHAN 6 a 2M; sulla griglia anche a 10k, 50k, 100k e 1M) |
| Velocità d'aria | **2M (FSK)**, codice 7 |
| Seriale | **115200 8N1** (a 9600 la seriale limita a circa 7 kbit/s) |
| Potenza | **17 dBm** (con i moduli vicini; 27 dBm solo con attenuatore) |

**Dati su cui poggia** (tutte le righe sono nel CSV `docs/misure/prova_e28.csv`):
- **Frequenza, 2430 contro 2424 MHz:** a 10k, frame da 250 byte, pausa 0,6 s: 2424 MHz **183/200**, 2430 MHz **200/200**. Con pausa 0,35 s a 2424 MHz 190/200. Con pausa 0,05 s la perdita è alta a tutte e due (76-79/200 e 82/200): dipende dal ritmo di invio, non dalla frequenza. RSSI del canale a 100k, 30 s: campioni ≥ `0xb0` 13/300 a 2424 MHz, 4/300 a 2430 MHz.
- **Velocità d'aria, a 2430 MHz:** con 100 frame da 100 byte e pausa 0,1 s **100/100 a 10k, 50k, 100k, 1M e 2M** (nessuna differenza di perdita; a 10k la latenza è di 894 ms, da 50k in su 52-69 ms). Con 200 frame, pausa 0,01 s: **2M 200/200 e 200/200**, 1M 200/200 e 199/200; con pausa 0,03 s stesso risultato. Con pausa 0 perdono tutti e 1M molto più di 2M (51 % e 81,5 % contro 8,5 % e 15,5 %). 2M ha quindi la perdita più bassa fra quelle provate a ritmo alto, a pari capacità.

**Che cosa questa scelta NON dimostra:**
- **Solo moduli vicini, 17 dBm, nessuna distanza.** A distanza una velocità d'aria più bassa darà in generale più margine di collegamento: **non misurato**, e la sensibilità per velocità non è stata riletta sul manuale. La scelta di 2M vale per il collegamento a cortissima distanza; la prova `distanza` serve a verificarla.
- **Una sola misura per frequenza** (2424 e 2430 MHz); **2425 MHz (CHAN 5 a 2M, sotto 2427) non è mai stato provato**.
- **Piano di banda (9a):** 2430 MHz cade dentro **2427-2443 MHz, dove il piano ammette l'ATV se non c'è attività via satellite**; la sezione 9 consigliava canali sotto 2427 MHz. Le misure dicono 2430 MHz meglio di 2424 MHz in questo ambiente (Wi-Fi vicino); l'ambiente è uno solo.
- 50k e 100k non hanno prove di capacità; nessuna prova ripetuta.

**Per scegliere la frequenza con più efficienza serve una scansione RSSI della banda** (modo 1 a ogni frequenza della griglia, a una velocità d'aria sola), con il modulo nel posto dove si userà. Oggi richiede **due cambi di ponticelli per frequenza** (modo 3 per scrivere il canale, modo 1 per leggere), quindi poche frequenze alla volta.

### 10c. Scansione RSSI e chiusura delle misure (12/12/2026)

**Decisione dell'autore: le misure sul modulo si chiudono qui. La frequenza di progetto è 2430 MHz** (impostazione di 10b, `ebyte_e28.REFERENCE`). Non si fanno altre scansioni.

**Scansione fatta** (modo 1, 2M, 17 dBm, ambiente con più di 10 dispositivi Wi-Fi vicini, **un ascolto da 30 s, 300 byte, per frequenza, nessun modulo che trasmette**). Byte grezzi, **non calibrati in dBm**; comanda `prova_e28.py rssi --secondi 30 --baud 115200`:

| MHz | mediana | p90 | max | modulo |
|---|---|---|---|---|
| 2400 | 166 | 170 | 191 | USB0 |
| 2405 | 159 | 162 | 166 | USB1 |
| 2410 | 163 | 166 | 209 | USB0 |
| 2415 | 159 | 162 | 199 | USB1 |
| 2424 | 157 | 160 | 222 | prova precedente, 100k |
| 2430 | 157 | 161 | 197 | prova precedente, 100k |

Lettura: **2424 e 2430 MHz hanno la mediana più bassa**, 2400 e 2410 MHz la più alta. Le righe sono state misurate con moduli e velocità diversi (USB0 e USB1; 100k contro 2M) e **a tempi diversi**: **non provato** che la differenza fra 2405/2415 e 2424/2430 sia più grande della variazione fra una misura e l'altra. **Non misurati:** 2420, 2425 e le frequenze sopra 2430 MHz (il giro 3 è stato annullato).

**Perché i ponticelli non servono nell'uso reale.** Il modulo tiene la configurazione (frequenza, velocità d'aria, potenza, seriale) nella sua memoria: **si scrive una volta in modo 3 e poi il modulo resta in modo 0 (trasmissione trasparente) per sempre**, senza toccare i ponticelli né l'alimentazione. I cambi di modo servivano **solo alla caratterizzazione**: modo 3 per riscrivere la frequenza a ogni misura, modo 1 per l'RSSI del canale. Nel prodotto: `scrivi` una volta (di base già 2430 MHz, 2M, 115200, 17 dBm), poi modo 0. Il modo 1 non è necessario al funzionamento. Se in futuro serve cambiare impostazione sul campo, si pilotano M0, M1 e M2 da GPIO del nodo (idea non provata).

### 10d. Programma per il PC e pacchetto Ubuntu (12/12/2026)
Dopo le prove e la decisione di 10c è stato realizzato un **programma grafico per il PC** che rifà le operazioni della giornata, e un **pacchetto Ubuntu** per installarlo.
- **Programma:** `tools/e28_config.py` (logica dello spettro in `tools/e28_spettro.py`). Legge e scrive la configurazione dei moduli con la frequenza in MHz (di base la decisione: 2430 MHz, 2M, 115200, 17 dBm), indica **quali ponticelli aprire e chiudere** per i modi 3, 0 e 1 (riquadro giallo sul modo richiesto), controlla i **permessi delle porte seriali** (e aspetta le riaccensioni), misura l'**RSSI** del canale, prova il collegamento A→B e disegna lo **spettro 2400-2500 MHz** con la barra del Wi-Fi visto dal PC, i **canali Wi-Fi 1-13** e le misure RSSI del modulo. Icona sul Desktop del portatile dell'autore.
- **Pacchetto:** `packaging/e28-config_0.1.0_all.deb`, costruito con `sh tools/build_deb_e28.sh`; installazione `sudo apt install ./e28-config_0.1.0_all.deb`; comando `e28-config` e icona nel menu. Python puro: dipende da `python3`, `python3-tk`, `python3-serial`. **Dopo ogni modifica ai file che contiene (`e28_config.py`, `e28_spettro.py`, `ebyte_e28.py`, `uart_frame.py`, `frame_mesh.py`, `uartlink.py`, la scheda e le misure) il pacchetto si ricostruisce e si ricommit.**
- **Provato:** programma con moduli finti e la finestra vera (`tests/app/test_e28_config.py`, 41 controlli); pacchetto con `lintian` senza segnalazioni e programma estratto avviato con il Python di sistema 3.8. **Con moduli veri:** l'autore ha provato il programma il 12/12/2026 e riferisce che funziona (**dichiarazione sua, senza log: non so quali funzioni abbia usato**). **NON provato:** l'installazione vera con `apt` e le versioni recenti di Ubuntu.
- **Dettagli e limiti** (che cosa mostra lo spettro e che cosa no): [`e28-riferimento.md`](e28-riferimento.md), sezione 8.
