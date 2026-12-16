# Applicazione di prova (misure e, più avanti, immagini)

> **Nota del 08/12/2026 — la voce V2 è abbandonata nel firmware V3.** Il banco radio V3 si prova con due schede con il firmware «mobile» (modo Dati); la voce V2 non c'è più. Vedi [voce-standard-v3.md](voce-standard-v3.md) (voce standard, voce diretta, ripetitore del nodo). La voce V2 costava circa 168 kB di RAM, troppi per la T3 e la T-Beam: vedi [voce-standard-v3.md](voce-standard-v3.md).


Programma con interfaccia grafica per fare le prove con meno fatica: **due monitor seriali** (scheda A e scheda B), **tasti rapidi**, una **tabella dei risultati**, la preparazione di **immagini fittizie** e l'**invio dei risultati su GitHub**. Funziona con il [firmware di misura](firmware-misura.md). Sta in [`app/`](../app).

> **Stato (21/11/2026): scritta e provata con schede finte, non ancora con schede vere.** La logica ha prove sul PC (`python3 tests/app/test_core.py`), l'interfaccia è provata con uno schermo virtuale e con schede finte che rispondono come il firmware (`tests/app/test_gui.py`). **Non sono provati**: il collegamento con la seriale vera, la comunicazione con GitHub (provata solo con una rete finta) e Windows/Mac (provata solo su Linux).

## Avvio
Serve Python 3.10 o successivo con Tkinter (su Windows e Mac è già incluso; su Linux `sudo apt install python3-tk`).
```bash
pip install -r app/requirements.txt
python3 app            # schede vere
python3 app --simulate # due schede finte, per vedere come funziona senza hardware
```
Su Windows: `py app`. Nessuna installazione: si lancia dalla cartella del progetto.

## Come si usa
1. Collega le due schede (firmware di misura già caricato, antenna o carico collegati) e per ognuna scegli la porta e premi **Collega** (921600 baud). Accanto al pulsante compare l'indicatore (`○ scollegata`, `… apro la porta`, `● collegata`, `✗ errore`, `✗ porta persa`) e nel monitor la riga `[sistema] collegata a ...`. L'apertura della porta riavvia la scheda: dopo circa due secondi l'app manda da sola `INFO` e compare il chip riconosciuto.
2. **F1** chiede `INFO` a entrambe. Scrivi il nominativo e premi **F2**.
3. Scegli il modo (L1-L13 LoRa, F1-F6 FSK, come in [scala-modi.md](scala-modi.md)) e premi **F3**: lo imposta su entrambe, con frequenza, potenza e dimensione del pacchetto.
4. Inserisci l'**attenuazione totale misurata** col NanoVNA e premi **F4**: la scheda scelta come trasmettitore (A o B) manda N pacchetti, l'altra ascolta, e nella tabella compare una riga con pacchetti ricevuti, perdita, RSSI, SNR e deriva di frequenza. Cambia l'attenuazione e ripeti.
5. **F8** salva il CSV; la scheda **GitHub** lo manda.

La riga dei comandi sotto ogni monitor accetta qualunque comando del firmware (`HELP`, `MODE ...`), con la cronologia sulle frecce.

## Prove sul campo con una scheda per stazione (22/11/2026)
Scheda **Prove sul campo**: ogni collega ha **una scheda** collegata al proprio computer; ci si accorda a voce (per esempio su un'altra banda) su ruolo e orario UTC.

1. **Orologio.** In alto compare l'ora UTC con la sorgente usata e la sua incertezza. Le sorgenti sono tre, e l'app sceglie quella con l'incertezza minore (le sorgenti più vecchie di 15 minuti si scartano):
   - **NTP**: premi "Sincronizza NTP" (server `pool.ntp.org`, cambiabile). Serve Internet (anche dal telefono in hotspot). Incertezza tipica: la metà del ritardo di rete, da pochi a qualche decina di millisecondi.
   - **GPS**: scegli una porta seriale (o USB, per esempio `/dev/ttyACM0`, con la velocità, di base 9600) **oppure un GPS Bluetooth accoppiato** (compare nel menu dopo "Aggiorna"; vedi [gps-bluetooth.md](gps-bluetooth.md)) e premi "Collega GPS". Il Bluetooth si collega da solo, senza terminali; le caselle "Collega il GPS all'avvio" e "Riconnetti da solo" lo rendono automatico. "Calibra il ritardo del GPS con NTP" misura il ritardo della frase (con il GPS fermo) e porta l'incertezza da ±0,4 s a circa ±0,1 s. Legge le frasi NMEA (RMC, GGA, ZDA, con somma di controllo) e mostra fix, satelliti, HDOP, posizione e locatore. **Senza PPS l'ora dalle frasi ha un'incertezza onesta di circa ±0,4 s**: il ricevitore può ritardare la frase di 100-500 ms e non lo sappiamo. Con un GPS che porta il segnale **PPS sul pin DCD** dell'adattatore seriale, spunta "PPS sul pin DCD": lo scarto è allora quello del fronte, con incertezza di pochi millisecondi.
   - **Rollover della settimana GPS:** i ricevitori costruiti prima del 2019 danno la data indietro di 1024 settimane (19,6 anni; il Nokia LD-3W dava il 22/11/2026 come 08/04/2007). L'app lo **corregge** con l'anno del computer e **scarta** le ore GPS lontane più di due giorni dal computer. Un GPS Bluetooth: vedi [gps-bluetooth.md](gps-bluetooth.md).
   - **Computer**: se non c'è altro si usa l'orologio del computer, con 1 s di incertezza dichiarata.
   - Se hai sia GPS sia NTP, la riga mostra la **differenza fra i due** (un controllo incrociato).
2. **Le stazioni.** La mia posizione viene dal GPS (se ha il fix) oppure dalla casella scritta a mano (`lat,lon` o locatore). Per il collega scrivi nominativo e posizione, oppure li importi con la sua riga (punto 4). L'app calcola **distanza e direzione**.
3. **Appuntamento.** Scegli il ruolo (Trasmetto o Ricevo) e la scheda, scrivi **T0 in UTC** (`2026-11-22 10:30:00` oppure solo `10:30:00`) e premi "Programma la prova". Modo, frequenza, potenza, pacchetto, quanti e intervallo sono quelli della scheda Misure (devono essere uguali). L'app configura la scheda e poi **aspetta l'ora esatta** con l'orologio scelto; chi riceve parte con un anticipo (di base 5 s) e ascolta fino a 10 s dopo l'ultimo pacchetto. Un conto alla rovescia mostra i secondi. "Copia le condizioni per il collega" mette negli appunti una frase da leggere o incollare. L'orario deve essere almeno 5 s nel futuro.
4. **Risultati.** Finita la prova la riga compare nella tabella, con l'errore di partenza (ms) e la sorgente dell'orologio. **Copia i miei dati** mette negli appunti una riga `VOLORA-PROVA 1 call=... loc=... lat=... lon=... t0=... role=... mode=... ...`; il collega la incolla con **Incolla i dati del collega…**: l'app unisce le due metà (il trasmettitore ha i pacchetti inviati, il ricevitore quelli ricevuti, RSSI, SNR e deriva), calcola **perdita e distanza** e **avvisa** se gli orari differiscono di più di 5 s, se i modi o le frequenze sono diversi, o se i conteggi non tornano. "Salva CSV di rilievo" scrive un file con le colonne di `docs/misure/modello-rilievo.csv`.

**Quanta precisione serve (decisione del 22/11/2026).** Per le prove a orario concordato **basta poco**: chi riceve parte con 5 secondi di anticipo e ascolta fino a 10 secondi dopo l'ultimo pacchetto, e un pacchetto LoRa dura da decine di millisecondi a secondi. Quindi **un'ora esatta entro un secondo o due è sufficiente**: vanno bene sia l'**NTP** (±20 ms circa) sia il **GPS da solo** (±0,4 s senza calibrazione) sia l'orologio del computer se è sincronizzato. Il pulsante di calibrazione del GPS è **facoltativo**; PPS, GPSDO e simili servono solo per misure di tempo vero, che non sono lo scopo di queste prove, e non sono alla portata di tutti i radioamatori.

**Con una scheda sola F5 e F6 funzionano** (F5 trasmette, F6 ascolta sulla scheda collegata). F4 (misura completa) resta per due schede sullo stesso computer.

**Cosa NON è provato:** NTP e GPS **veri** (la logica è provata con un server NTP finto in locale e con frasi NMEA finte, anche con PPS), la scheda con una seriale vera, e il comportamento su due computer. Il limite sull'orario di partenza è quello dell'orologio meno preciso fra i due, più il tempo che la scheda impiega a cominciare dopo il comando (millisecondi, trascurabili rispetto ai tempi in aria di LoRa).

**Serie di modi nella scheda Prove sul campo:** il campo **Serie di modi** (per esempio `R11,R12,R13,R14`) programma più prove una dopo l'altra da un solo T0: il piano dipende solo da T0, dai modi e dai parametri, quindi i due colleghi lo ricavano uguale. A fine serie **Copia tutte** e **Incolla i dati del collega…** (anche più righe insieme, abbinate per modo e T0). Provato con le schede finte; guida in [prova-gradini-lenti.md](prova-gradini-lenti.md).

## Tasti rapidi
| Tasto | Azione |
|---|---|
| F1 | `INFO` a entrambe |
| F2 | `CALL` (nominativo) a entrambe |
| F3 | modo, frequenza, potenza e pacchetto su entrambe |
| F4 | un punto di misura, con riga di risultato |
| F5 | solo TX |
| F6 | solo RX per 60 s |
| F7 | portante per il misuratore di potenza (10 s) |
| Esc | **STOP** immediato |
| F8 | salva il CSV |
| F9 | scheda GitHub |
| F10 | serie di modi fra le due schede (per esempio R11-R14), intervallo calcolato dal tempo in aria; vedi [prova-gradini-lenti.md](prova-gradini-lenti.md) |
| Ctrl+L | pulisce i monitor |

## Invio dei risultati su GitHub
- **2a, senza token (per tutti):** apre nel browser la pagina "nuova segnalazione" del repository già compilata con le note e la tabella; tu **allegi il CSV** e invii. Se il testo è troppo lungo per l'indirizzo viene accorciato (il CSV completo si allega).
- **2b, con un token (per i collaboratori con permesso di scrittura):** crea un ramo `misure/NOMINATIVO-data`, carica CSV e note in `docs/misure/` e apre una **richiesta di modifica** (PR). Il token si crea in GitHub (Settings, Developer settings) con permesso di scrittura sul repository; **non viene salvato** se non spunti "Ricorda" (in quel caso sta in chiaro in `~/.config/volora-misure/config.json`, con permessi ristretti).
- Le note e i nomi delle schede si scrivono nella stessa scheda. Nelle note e nei dati si indicano nominativo, locatore e, se c'è, la posizione GPS ([regole-radioamatoriali.md](regole-radioamatoriali.md)).

## Immagini di prova
La scheda **Immagini** prepara gli oggetti per le prove del [protocollo immagini](protocollo-immagini.md): un **blocco di byte pseudocasuali** di dimensione a scelta (con CRC32), uno **schema di prova PNG** a larghezza e altezza a scelta (gradiente, griglia, cerchio, barre) oppure un **JPEG progressivo** (serve Pillow). I file vanno in `~/volora-immagini/`. Per ogni oggetto mostra il **tempo stimato per ogni gradino** della scala (da `tools/protocollo_immagini.py`), per la coppia SX1278 o SX1262.
**L'invio via radio non c'è ancora**: serve il firmware della fase 3. L'applicazione è fatta perché la stessa scheda diventi il punto di invio quando il firmware lo permetterà.

## Come è fatta
| File | Contenuto |
|---|---|
| `app/volora_misure/core.py` | logica: modi, righe della seriale, CSV, note, GitHub, immagini, impostazioni |
| `app/volora_misure/serialio.py` | porta seriale vera e schede finte |
| `app/volora_misure/runner.py` | sequenza di una misura fra due schede |
| `app/volora_misure/timesync.py` | orologio, NTP, GPS (NMEA e PPS), appuntamento |
| `app/volora_misure/geo.py` | distanze, direzioni e locatore Maidenhead |
| `app/volora_misure/field.py` | righe di scambio, unione dei risultati e CSV di rilievo |
| `app/volora_misure/gui.py` | interfaccia Tkinter |
| `tests/app/` | prove della logica e dell'interfaccia |


## Banco radio V3 (scheda «Banco radio V3», 04/12/2026)
Automatizza le misure di **perdita frame per gradino** (R0-R2 FSK, R3-R14 LoRa) del [firmware V3 mobile](docs/prove-campo-lora-fsk.md), **senza il protocollo delle immagini**, e raccoglie tutto in **un solo registro**.
1. Nella scheda **Misure** collega le due schede con la velocità **115200** (accanto alla porta c'è ora una casella con la velocità: 921600 per il firmware di misura, 115200 per il V3 mobile). All'apertura la porta riavvia la scheda; l'app chiede `STATO` invece di `INFO`.
2. Nella scheda **Banco radio V3** scegli chi trasmette (A o B), i **gradini** (per esempio `0,1,2,4`), i **frame per prova** (di base 200), le **pause** fra i frame in ms (per esempio `0,5,20`) e le **impostazioni radio** da confrontare: `base`, `radiolib` (AGC/AFC come RadioLib), `filtro200`, `filtro250` (filtro di ricezione), `gauss05` (filtro gaussiano in trasmissione), `pre96` (preambolo da 12 byte), `afc0`. Si può chiedere anche il verso opposto e le ripetizioni.
3. **Avvia il banco.** Per ogni punto l'app: imposta le due schede (`FSKTUNE`, `FSKAGC`), mette la ricevente in ascolto (`FSKRX`), fa partire la trasmittente (`FSKTX`) e legge l'esito. In tabella compaiono ricevuti, percentuale, corrotti, persi e lo **schema delle perdite** (isolate, a blocchi, periodica ogni N, comprese le prime); in fondo la durata stimata. **Stop** ferma al punto successivo.
4. **Un solo registro** `banco-AAAAMMGG-HHMMSS.log` (nella cartella scelta, di base `banco/` accanto alla configurazione dell'app) con le righe di **tutte e due le schede** e i comandi mandati, ciascuna con l'ora al millisecondo, più gli eventi del banco (`[BANCO]`); un **CSV** con lo stesso nome e una riga per punto (colonne in `banco.py`, separatore `;`). Alla fine del piano l'app chiede `STATO` a entrambe (pausa, gradino, interrupt della radio, ciclo massimo).

**Provato:** logica (`tests/app/test_banco.py`: piano, analisi dello schema delle perdite, esecuzione, CSV, registro, stop) e interfaccia (`tests/app/test_gui.py`) **con schede finte** (perdita per gradino e per impostazione, un modello fittizio). **Non provato:** con le schede vere (porta seriale a 115200, tempi di avvio, comandi `FSKRX`/`FSKTX` del firmware).


### Diagnosi R0 in un solo clic (04/12/2026)
Nella scheda **Banco radio V3** il pulsante **«DIAGNOSI R0 completa (un clic)»** (e **«Diagnosi rapida»**, circa metà tempo) lancia da solo **tutto il piano**, senza impostare niente a mano, **in tutti e due i versi** (A→B e B→A):
1. **Controlli iniziali** (finiscono nel registro): `STATO`, `MODO` e `POWER` di tutte e due le schede; se una è in **modo VOCE** o non risponde, la prova non parte e lo dice.
2. **Base, ripetuta:** R0, R1, R2 e R4 (LoRa, di confronto), 200 frame (100 nella rapida), pausa 0.
3. **Pausa fra i frame:** R0 e R1 con 3, 10 e 30 ms.
4. **Impostazioni radio:** R0 e R1 con `radiolib` (AGC/AFC come prima), `afc0`, `filtro200`, `filtro250`, `gauss05`, `pre96` e `combo` (filtro 250 + gaussiano + preambolo da 96 bit).
5. **Sommario con le conclusioni** (nel registro come `[SOMMARIO]`, nel file `.sommario.txt` accanto al registro e al CSV): percentuale di frame interi per gradino e per verso, effetto della pausa, effetto di ogni impostazione, schema delle perdite, e frasi del tipo «la pausa aiuta (…), il ricevitore non fa in tempo a rimettersi in ascolto», «`filtro250` migliora (59% → 86%): filtro troppo stretto», «i due versi sono diversi: guasto di una scheda», «nessuna impostazione cambia R0: la causa è altrove, ripetere con attenuatori». Le regole sono semplici (soglia di 10 punti percentuali) e servono a **indirizzare** la correzione, non a sostituire il giudizio.

Quello che si fa a mano prima: schede ferme nella posizione e con la potenza (`POWER`) che si vuole misurare, in **modo DATI**, firmware V3 mobile con i comandi del banco, velocità **115200**. Per confrontare **livelli diversi** si ripete la diagnosi con attenuatori diversi fra le schede (10, 20, 30 dB) o a distanze diverse: ogni diagnosi ha il suo registro. Durata: circa 10-15 minuti la completa, 5-8 la rapida. **Provato con le schede finte** (`tests/app/test_banco.py`: 48 punti, sommario, controlli iniziali, scheda in modo VOCE); **non con schede vere**.

### Preparazione automatica delle schede (04/12/2026)

Si parte da due schede con il firmware mobile V3 appena installato, **senza nominativo**. Nella scheda «Banco radio V3» si scrivono i due nominativi (come nel banco misure), potenza (default 2 dBm) e frequenza (default 433.475 MHz), e si lascia attiva la casella di preparazione automatica. «Prepara le schede ora» la esegue da sola; «Diagnosi R0» e «Avvia» la eseguono prima della prova.

Per ogni scheda: `STATO` → `CALL` (solo se diverso; la scheda si riavvia e l'app attende il riavvio) → `MODO DATI` (se la scheda è in modo Voce; riavvio) → `POWER` → `FREQ` → `BEACON OFF`, `GAP 0`, `GRADINO AUTO`, `FSKTUNE 0 0 0`, `FSKAGC 6 1` → `STATO` di controllo. I nominativi sono validati (3-8 caratteri alfanumerici, diversi fra le due schede). Ripetendo la preparazione su schede già pronte non c'è nessun riavvio. Il nominativo è salvato nella configurazione dell'app.

**Provato:** con le schede finte dell'app (test `tests/app/test_banco.py`, `tests/app/test_gui.py`). **Non provato su schede vere:** tempi reali di riavvio dopo `CALL`/`MODO` e le risposte reali del firmware ai comandi.


## Banco radio V3: rapporto di qualità della ricevente (11/12/2026)
Come il nodo manda al reflector il rapporto di qualità della sua ricezione (`docs/reflector-v3.md` 12h), la scheda **ricevente** del banco (`FSKRX`) stampa ora, prima della riga dell'esito, `[banco] qualita' R<n>: rssi_medio … rssi_min … snr_medio … snr_min … (su N frame interi)`: RSSI e SNR medi e minimi dei soli frame arrivati interi (SNR solo per i gradini LoRa, «-» in FSK). Il banco dell'app li legge e li aggiunge al CSV (colonne `rssi_medio`, `rssi_min`, `snr_medio`, `snr_min`) e al registro. Un firmware vecchio, senza la riga, lascia le colonne vuote. **Provato sul PC con le schede finte (`tests/app/test_banco.py`); il firmware della scheda va compilato dalla CI e provato su schede vere.**
