# Messaggi vocali e testo sul V3, testi predeterminati, ora dai beacon (decisioni del 02/12/2026)

**Stato:** decisioni prese, **nulla ancora realizzato né provato** (né sul PC né su schede). Vincolo di partenza: nodi, ripetitori e stazioni mobili **continuano a usare il protocollo V2 per la voce in tempo reale a 3200**, che il V3 non sostituisce ([compatibilita-v2.md](compatibilita-v2.md)).

## 1. Messaggio vocale e testo libero come oggetti V3
- Il **messaggio vocale** è un **oggetto V3 di tipo «voce»**: i frame Codec2 a 3200 bit/s impacchettati in pezzi, con la stessa OFFER, gli stessi gradini, la ritrasmissione selettiva e la conferma delle immagini. Il **testo libero** è un oggetto di tipo «testo». Valgono le tre modalità d'invio (punto-punto, CQ di gruppo, via nodo) e il destinatario in HELLO e OFFER.
- La **voce in tempo reale resta V2, invariata.** Il messaggio vocale e il testo del V2 (modo 7) restano comprensibili al V3 per la retrocompatibilità, ma i nuovi invii passano dagli oggetti.
- Da fare: il campo tipo dell'OFFER ha già `objType`; vanno definiti i valori «voce» e «testo», il formato dei pezzi di voce (durata di un pezzo, numero di frame Codec2 per pezzo) e la riproduzione di un messaggio incompleto.

## 2. Testi predeterminati dal dispositivo mobile
- Un **frame V3 breve**, senza sessione e senza orologio: codice del testo (1 byte), nominativo, **posizione** (locatore o GPS salvato: sempre presente, come per ogni trasmissione) e rapporto. CAD prima del PTT e **doppia copia** come nel V2. Funziona **senza telefono, senza GPS e senza NTP**.
- Il nodo V3 lo ritrasmette. I testi stanno in una **tabella comune** (da compilare con l'autore; la tabella V2 è il punto di partenza).
- Da fare: il tipo di frame (un sottotipo mesh o un tipo nuovo), la tabella, la regola di ripetizione del nodo.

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
