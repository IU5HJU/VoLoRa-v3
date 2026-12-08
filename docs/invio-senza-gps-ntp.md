# Invio senza GPS, senza NTP, senza telefono

> **Nota del 08/12/2026 — la voce V2 è abbandonata nel firmware V3.** I testi V3 (TESTO 14/12, senza GPS, NTP o telefono) sono il **solo** testo del V3: la voce V2 e il testo V2 (modo 7) non sono più nel firmware V3 (nel nodo restano solo con il ripetitore spento). Vedi [voce-standard-v3.md](voce-standard-v3.md) (voce standard, voce diretta, ripetitore del nodo) e [compatibilita-v2.md](compatibilita-v2.md). Quello che segue, dove parla della voce V2, è **storico**.


> **Aggiornamento 03/12/2026 (snellimento):** Wi-Fi della scheda e pagina per iPhone **tolti**; testi predeterminati nell'**app** (C_TEXT_SEND con il testo); Sysop **nell'app** (firma e verifica nel telefono, `C_SYSOP_TX`/`E_SYSOP_RX`); registro della scheda via Bluetooth (`C_LOG`/`E_LOG`). Dettagli e misure in [snellimento-firmware.md](snellimento-firmware.md). Dove questa pagina parla di Wi-Fi, iPhone, WebSocket o cinque testi nella scheda, vale quanto detto qui.

**Stato (02/12/2026):** frame, comandi, ricezione e scarto della seconda copia sono **scritti e provati sul PC** (Python, C++ con vettori, Station vere, pagina del telefono con la scheda finta). Il collegamento in `main_mobile.cpp` si compila solo in CI. **Nessuna prova su schede.**

Richiesta dell'autore (02/12/2026): il dispositivo mobile deve poter mandare **da solo** alcuni messaggi di testo predeterminati, **senza l'appoggio del cellulare, del GPS o dell'NTP**. È la particolarità che rende il V3 utile anche quando tutto il resto manca: un portatile in una valle senza copertura, con la sola radio.

## 1. Cosa si può fare e cosa no senza ora
| Funzione | Senza GPS, telefono né NTP |
|---|---|
| **Testo predeterminato** (frame TESTO) | **sì**: nessuna sessione, nessun orologio |
| Identificazione, beacon corto (7 byte, solo nominativo) | sì |
| Messaggi del SYSOP V2 (modo 5) | invariati (sono della V2) |
| Voce V2 a 3200 e testo V2 | invariati |
| Immagini punto-punto, CQ di gruppo (risposte a slot dal frame) | sì: gli slot partono dal frame ricevuto, non dall'ora |
| **Turni a orologio** (ping-pong, GRUPPO con `start_utc`, beacon a slot) | **no, finché l'ora non c'è**: la stazione sta zitta e lo dice sul display e nel frame |

Appena una sorgente c'è (il telefono si collega, un beacon con l'ora arriva dal vicino, il GPS aggancia), l'orologio si imposta e le funzioni a turni si accendono da sole: [coordinamento-orario.md](coordinamento-orario.md).

## 2. I testi predeterminati
- **Cinque testi a campo libero** (`TEXT1`...`TEXT5`), come nella V2: 1-150 caratteri ASCII stampabili (0x20-0x7E), **senza `{` e `}`** (lo stesso testo si può inoltrare sulle reti a pacchetto). I testi sono quelli della V2 ma **si scrivono tu**: si impostano dalle pagine di configurazione o dalla seriale; `NONE` svuota il posto; si salvano nella memoria della scheda.
- **Seriale:** `TEXT` (elenco), `TEXT n` (legge), `TEXT n <testo>` (imposta: il testo è il resto della riga, può avere spazi), `TEXT n NONE`, `SENDTEXT n` (invia). Con `LOC <locatore>` si salva la posizione fissa (6 caratteri, per esempio `JN53ml`).
- **Pagina del telefono** (sezione «2b»): cinque campi con **Salva** e **Invia**, lettura dalla scheda alla connessione e l'ultimo testo ricevuto con nominativo, posizione, RSSI e SNR. Comandi BLE `C_TEXT_SET/GET/SEND`, eventi `E_TEXT` ed `E_TEXT_RX` ([ble-telefono.md](ble-telefono.md)).
- **Pagina del nodo** (`site/nodo.html`) e comando via radio del SYSOP: il testo di identificazione del nodo e i testi si possono impostare da remoto con il frame SYSOP_TESTO ([messaggi-v3.md](messaggi-v3.md), punto 7); la pagina del nodo è ancora da fare.

## 3. Il frame TESTO (mesh 14/12)
| Byte | Campo |
|---|---|
| 0-1 | `0x3E 0x0C` (frame 14, sottotipo 12) |
| 2-7 | nominativo compatto |
| 8-14 | **posizione** (7 byte: locatore o GPS salvato): **sempre presente** |
| 15 | identificativo dell'invio |
| 16 | lunghezza del testo |
| 17... | testo ASCII |

Da **19 a 167 byte** (a R10 il più lungo dura 6,2 s). **Niente sessione, niente orologio, niente OFFER.**
- **Posizione:** la regola del progetto vale come sempre. Se il dispositivo ha telefono o GPS usa quella; **altrimenti usa il locatore fisso** (`LOC`). Senza nessuna posizione l'invio **non parte** e lo dice ([regole-radioamatoriali.md](regole-radioamatoriali.md)).
- **Rapporto:** lo misura chi riceve (RSSI e SNR del frame) e lo mostra con il testo.
- **Due copie a un secondo** (come la V2, `kTextRepeatGapMs`), con lo **stesso identificativo**. **CAD prima del PTT** lo fa la radio.
- **Ricezione:** chi riceve scarta la seconda copia (stesso nominativo e identificativo entro 60 s, ultimi 8 invii) e tiene l'ultimo testo con RSSI e SNR; un testo con un carattere non valido, lunghezza sbagliata o tipo di posizione sconosciuto è scartato.
- Il **nodo V3** lo ritrasmette (da fare: regola di ripetizione).

## 4. E i messaggi più lunghi?
- **Testo libero lungo e messaggio vocale** viaggiano come **oggetti V3** (`OBJ_TEXT = 2`, `OBJ_VOICE = 3` nel tipo dell'OFFER): stessi gradini, ritrasmissione selettiva e conferma delle immagini, punto-punto, CQ di gruppo o via nodo. Il messaggio vocale è fatto di pezzi da 16 byte (pezzo 0 = intestazione, poi 2 frame Codec2 a 3200 bit/s per pezzo, 40 ms) fino a 163,8 s; incompleto, si ascolta fino al primo pezzo mancante ([messaggi-v3.md](messaggi-v3.md), punto 6). Il codec e la riproduzione non ci sono ancora.
- La **voce in tempo reale resta V2** a 3200, invariata: un solo nodo fa V2 per la voce e V3 per immagini e testo ([compatibilita-v2.md](compatibilita-v2.md)).

## 5. Provato sul PC
- Frame TESTO, validità, cinque testi e scarto della copia: **1469 controlli** contro il Python (`vettori/testoframe.txt`), `tests/sim/test_testi.py`.
- Comandi `TEXT`/`SENDTEXT`, invio con due copie e **una sola consegna** per ricevente, secondo invio come nuovo testo, posizione sempre presente: `tests/test_testo_station.cpp`.
- Pagina del telefono (Salva, Invia, testo non valido rifiutato nella pagina, testo ricevuto con RSSI e SNR) e ponte: `tests/page/run_telefono.js`, `tests/test_live.cpp`.

## 6. Aperti
1. Pagina di configurazione del **nodo** e ritrasmissione dei TESTO da parte del nodo.
2. **Tasto di invio** sul dispositivo (senza telefono) e la voce di menu per scegliere il testo.
3. Quanto tempo prima di una trasmissione aspettare dopo il CAD e come evitare la collisione fra due mobili che mandano insieme (oggi due copie a un secondo).
4. Messaggio sul display «ora non disponibile: turni sospesi» e indicazione nel frame dell'incertezza non dichiarata.
