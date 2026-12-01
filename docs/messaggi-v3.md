# Messaggi vocali e testo sul V3, testi predeterminati, ora dai beacon (decisioni del 02/12/2026)

**Stato:** decisioni prese, **nulla ancora realizzato né provato** (né sul PC né su schede). Vincolo di partenza: nodi, ripetitori e stazioni mobili **continuano a usare il protocollo V2 per la voce in tempo reale a 3200**, che il V3 non sostituisce ([compatibilita-v2.md](compatibilita-v2.md)).

## 1. Messaggio vocale e testo libero come oggetti V3
- Il **messaggio vocale** è un **oggetto V3 di tipo «voce»**: i frame Codec2 a 3200 bit/s impacchettati in pezzi, con la stessa OFFER, gli stessi gradini, la ritrasmissione selettiva e la conferma delle immagini. Il **testo libero** è un oggetto di tipo «testo». Valgono le tre modalità d'invio (punto-punto, CQ di gruppo, via nodo) e il destinatario in HELLO e OFFER.
- La **voce in tempo reale resta V2, invariata.** Il messaggio vocale e il testo del V2 (modo 7) restano comprensibili al V3 per la retrocompatibilità, ma i nuovi invii passano dagli oggetti.
- Da fare: il campo tipo dell'OFFER ha già `objType`; vanno definiti i valori «voce» e «testo», il formato dei pezzi di voce (durata di un pezzo, numero di frame Codec2 per pezzo) e la riproduzione di un messaggio incompleto.

## 2. Testi predeterminati dal dispositivo mobile
**Precisazione del 02/12/2026:** i testi sono quelli della V2, **cinque testi a campo libero** (`TEXT1`...`TEXT5`: 1-150 caratteri ASCII stampabili, senza `{` e `}`), **impostati dalle pagine di configurazione**; `NONE` svuota il posto. Quindi il frame **porta il testo**, non un codice. **I messaggi del SYSOP della V2 (modo 5, firmati) restano invariati**: non passano dal V3.
- **Frame TESTO (mesh 14/12), realizzato solo sul PC:** corpo = nominativo (6 byte) + **posizione** (7: locatore o GPS salvato, sempre presente) + identificativo dell'invio (1) + lunghezza (1) + testo; da 19 a 167 byte. **Senza sessione, senza orologio, senza telefono, GPS o NTP.** Si manda **due volte a un secondo** (come la V2) con lo stesso identificativo; chi riceve scarta la seconda copia (stesso nominativo e identificativo entro 60 s, ultimi 8 invii). CAD prima del PTT: lo fa la radio.
- Il nodo V3 lo ritrasmette; il rapporto di segnale lo misura chi riceve (RSSI e SNR del frame), come per ogni frame.
- **Tipi di oggetto:** `OBJ_TEXT = 2` (testo libero lungo, più di un frame o con conferma) e `OBJ_VOICE = 3` (messaggio vocale) nel campo tipo dell'OFFER (`OBJ_BLOCK = 0` come prima).
- Riferimento Python: `tools/frame_mesh.py` (`enc_testo`, `valid_text`) e `tools/testi.py`; C++: `mesh_group.h` (`encTesto`, `decodeTesto`) e `texts.h` (`PresetTexts`, `TextDedupe`); 1469 controlli contro `vettori/testo.txt`.
- **Realizzato (02/12/2026, firmware):** comandi seriali `TEXT` (elenco), `TEXT n` (legge), `TEXT n <testo>` (imposta, il testo è il resto della riga), `TEXT n NONE` (svuota), `SENDTEXT n` (invia) e `LOC <locatore>` (posizione fissa del dispositivo se non ci sono telefono né GPS); i testi e il locatore si **salvano in memoria**. Comandi provati sul PC (`textCommand`, `tests/test_testo_station.cpp`); il collegamento a `main_mobile.cpp` **si compila solo in CI** e non è mai stato eseguito. `Station::sendText` manda le due copie a un secondo, `Station` riceve i TESTO, scarta la seconda copia e tiene l'ultimo (con RSSI e SNR).
- **BEACON periodico dentro la Station:** `startBeacon` (uno ogni 30 s ±3, con l'ora quando l'orologio è buono; comando `BEACON ON|OFF`, di base spento sul mobile) e adozione dell'ora dei BEACON sentiti. Prova con 5 Station in fila (la prima con GPS e PPS): a 1-4 salti incertezza 17, 28, 39 e 50 ms, errore massimo 2 ms, sempre dentro l'incertezza.
- **Da fare:** la configurazione dei testi **dalla pagina del telefono e dalla pagina del nodo** (oggi solo seriale), la ritrasmissione dei TESTO da parte del nodo, il tasto di invio sul dispositivo, il formato dei pezzi di voce e la riproduzione di un messaggio vocale incompleto.

## 3. Ora recuperata dalle periferiche
- **Il BEACON porta l'UTC in millisecondi e la sua incertezza** (un campo in più, nessun frame nuovo). Un nodo o un mobile con ora buona (GPS/PPS, NTP del nodo, telefono) lo mette; chi lo sente corregge il proprio `UtcClock` tenendo la **sorgente a incertezza minore** (come già per telefono e GPS), e la ripropone con l'incertezza aumentata di un termine per salto (deriva 20 ppm più il ritardo di un frame).
- Il ricevitore sa quando il frame è partito dal fine frame e dalla durata in aria del frame.
- **Realizzato (02/12/2026, solo PC):** il BEACON passa da 7 a **16 byte** con l'ora (secondi Unix 32 bit, millisecondi 16 bit, incertezza 16 bit in ms, salti 8 bit); il BEACON da 7 byte resta valido. Regola di adozione: vince l'incertezza minore (a parità la più recente); chi riceve aggiunge la **durata del frame in aria** e **10 ms per salto**; l'ora non si propaga oltre **4 salti** né si mette nel BEACON con incertezza sopra **1000 ms**. Riferimento Python: `tools/beacon_time.py` e `tools/frame_mesh.py`; C++: `clock.h` (sorgente `Beacon`, salti), `mesh_group.h` (`encBeaconTime`, `decodeBeaconTime`) e `beacon_time.h`; 2020 controlli contro `vettori/beacon.txt`.
- **Simulatore** (`tools/sim_ora_beacon.py`, prova `tests/sim/test_ora_beacon.py`): linea di 6 stazioni, la 0 con GPS e PPS (5 ms), quarzi ±20 ppm, errore di partenza e di rilevamento ±3 ms, perdita 10 %. L'errore vero resta **sempre dentro l'incertezza dichiarata**: incertezza mediana 5, 16, 27, 38 e 49 ms a 0-4 salti, errore massimo 15 ms; la stazione a 5 salti non ha l'ora. Con il GPS spento dopo 20 minuti la catena tiene l'ora: incertezza fra 48 e 89 ms al minuto 60, errore massimo 26 ms.
- Da fare: l'invio periodico dei BEACON con l'ora e la ricezione nel firmware (`main_mobile.cpp`, nodo), il valore reale dei 10 ms per salto (misura su schede) e la sorgente «nodo con NTP».

## 4. Mobile senza ora
- I testi predeterminati e l'identificazione **non usano slot a orologio**: bastano CAD e doppia copia.
- Le funzioni **a turni** (CQ a slot, ping-pong) restano **disattivate** finché l'orologio non è sotto la guardia del GRUPPO. Il mobile lo dice sul display e nel frame (incertezza non dichiarata).

## 5. Ordine proposto del lavoro
1. Formato del campo ora nel BEACON e la regola di propagazione, con vettori Python e C++ e un simulatore a più salti.
2. Tipi di oggetto «testo» e «voce» e il frame dei testi predeterminati, con vettori.
3. Aggancio del motore a orologio alla `Station` con l'ora recuperata dai beacon.
4. Prove su schede ([piano-prove-schede-v3.md](piano-prove-schede-v3.md), P4 e P8).
