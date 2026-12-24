# Messaggi di testo della chat: messaggio autonomo, non sessione dati (DECISO e scritto il 22/12/2026; PRIMA PROVA su schede il 23/12/2026)

**Stato (22/12/2026, sera): la scelta e' DECISA e realizzata sul PC, non provata su schede.** Il testo corto non e' piu' una sessione dati: e' un **pacchetto autonomo (MSG 14/15)** con ACK (MSG_ACK 14/16) solo per i diretti. Realizzati: formato (Python e C++ con vettori comuni), motore di invio e ricezione (`msg_engine.h`), collegamento alla `Station` (modo Dati) e alla voce standard (modo Voce), ponte Bluetooth (`C_MSG_SEND`, `E_MSG_ID/STATE/RX`), app Chat v24, spunta «compatibile MeshCom». **Cosa e' provato e cosa no: vedi §8.** Nasce dai log dei CQ del 22/12/2026 (80-132 s per un testo da 8-21 byte: 20 s di avviso a R5, 53-104 s di ricerca del CQ, 4-5 s di negoziazione, 1-2 s di dati) e dalle decisioni dell'autore (IU5HJU) sotto.

## 1. Decisioni dell'autore (22/12/2026)
1. **CQ: nessun ACK.** Con 1 o 100 ascoltatori gli ACK sarebbero piu' complessi dell'invio. Due copie, e basta.
2. **Messaggio diretto: ACK obbligatorio.** Serve certezza di consegna.
3. **Prima trasmissione a R10 + copia a R5.** R10: mobile in Dati a riposo e nodo a riposo. R5: mobile in Voce standard e nodo in voce. E' la regola gia' usata dagli «avvisi» (`ascolto-gradini-turni-v3.md` §3).
4. **«Si puo' andare piu' veloci»:** se chi riceve sente anche la copia a R5 lo segnala; da quel momento la chat con quel corrispondente usa il gradino piu' rapido.
5. **Via nodo (in futuro):** il nodo e' a riposo a R10, il messaggio e' un'unita' con identificativo (copie a R5 se il nodo e' in voce).
6. **La chat puo' essere serrata o lentissima** (risposte dopo decine di minuti): nessuna sessione tenuta aperta, ogni messaggio e' autonomo come un pacchetto di voce.
7. **Risposta al quesito «ha ancora senso un invio dati?»: NO per i testi corti.** Restano oggetti/sessione dati per immagini, file, vocali e testi lunghi.

## 2. Perche'
- Una sessione dati ha un costo fisso di 25-130 s (avviso a R5 10/20 s, ricerca a calendario con attese 5-10-20-40-60 s, negoziazione, richieste a pezzi, conferma finale); un testo da 150 caratteri sta in **un frame**.
- Cio' che serve a un messaggio (identita', arrivare a chi ascolta, ACK e ritentativi, memoria breve del corrispondente) non richiede una sessione.
- Il CQ di gruppo costruisce un elenco di partecipanti per i **dati**: per un testo a tutti e' inutile (e costa 53-104 s).

## 3. Cosa c'e' oggi e cosa manca (verificato nei documenti e in `tools/frame_mesh.py`)
- Frame **TESTO (mesh 14/12)**: intestazione + nominativo (6) + posizione (7) + identificativo (1) + lunghezza (1) + testo; **fino a 167 byte**; due copie a 1 s; chi riceve scarta la seconda (stesso nominativo e identificativo entro 60 s, ultimi 8 invii).
- **Manca:** il destinatario, la richiesta di ACK, il frame di ACK, il campo «via nodo», gli **accenti** (oggi solo ASCII stampabile, senza graffe, 150 caratteri: «e'» invece di «è» non va per una chat italiana).

## 4. Formato del frame (DECISO il 22/12/2026, vedi §4b; il testo che segue era la proposta)
**MSG** (nuovo sottotipo mesh, nome provvisorio): intestazione (2) + mittente (6) + **destinatario (6; tutti zero = CQ)** + posizione (7) + identificativo (1) + **flag (1)**: bit 0 «ACK richiesto» (sempre 0 per CQ), bit 1 «via nodo» (segue il nominativo del nodo, 6 byte), bit 2-3 «gradino di questa copia» (R5 / R10 / R11, per far sapere a chi riceve su quale ha sentito), bit 4 «modo compatibile MeshCom» (testo ASCII, 150 caratteri, senza graffe) + lunghezza (1) + **testo UTF-8** (al massimo circa 140 byte; i testi piu' lunghi restano oggetti). **ACK**: intestazione (2) + da (6) + a (6) + identificativo (1) + **gradini sentiti** (1: bit R5, R10, R11, copia 1/2) + RSSI (1) + SNR (1) = 18 byte.

## 4b. Decisioni del 22/12/2026 sul formato (risposte dell'autore) e modo compatibile MeshCom
- **Testo UTF-8 fino a 140 byte** (accenti e lettere italiane); i testi piu' lunghi o con altro restano oggetti dati.
- **Ogni copia dice il suo gradino** (2 bit nei flag) e **l'ACK ripete i gradini sentiti** con RSSI e SNR.
- **Ritentativi del diretto senza ACK:** subito 2 copie, poi dopo 10 s, 30 s, 2 min, 10 min (le ultime copie includono R11); dopo l'ultima «non consegnato» con Riprova.
- **Memoria «come ti ho sentito»: 10 minuti** per corrispondente.
- **MODO COMPATIBILE MESHCOM (richiesta dell'autore, 22/12/2026):** bit 4 dei flag. Con il bit acceso il testo deve essere **ASCII stampabile 0x20-0x7E, da 1 a 150 caratteri, senza graffe** (le regole del testo della v2 e di MeshCom, `docs/meshcom-v3.md`): cosi' il messaggio potra' **andare anche sulla rete MeshCom con una spunta**, recuperando il lavoro della v2 (escursione a tempo a 433,175 MHz, frame MeshCom `:`, firma automatica; `third_party/VoLoRa-v2/docs/meshcom-testo.md`). Oggi il bit si codifica, si decodifica e si controlla nelle prove (Python e C++, `msgframe.txt`); l'**invio su MeshCom non c'e' ancora** (decisioni aperte: chi trasmette sulla rete MeshCom, mobile o nodo; destinatario MeshCom per un CQ; la firma si somma ai 150 caratteri?). Riguarda solo il TESTO: la voce su MeshCom resta nel repository privato.
- Tutti gli altri bit dei flag (5-7) restano a zero e un frame con i bit di riserva accesi e' rifiutato.

## 5. I punti aperti e come sono stati chiusi (22/12/2026)
| # | Punto | Esito |
|---|---|---|
| 1 | Formato di MSG e MSG_ACK | **Deciso e scritto** (§4b, `tools/frame_mesh.py`, `mesh_group.h`). |
| 2 | Calendario dei ritentativi | **Deciso:** subito 2 copie a **R10 e poi R5** (ordine deciso il 23/12/2026, come nella decisione 3), poi +10 s, +30 s, +2 min, +10 min con **R11 di riserva** dal 3° tentativo; poi «non consegnato». Fatto nel motore. |
| 3 | Memoria «come ti ho sentito» | **Deciso: 10 minuti.** Fatto nel motore. |
| 4 | Copie a R11 | **Deciso:** dal 3° tentativo. Fatto nel motore. |
| 5 | Arbitro voce/dati per un testo in arrivo | **Fatto in modo semplice:** in Dati lo gestisce la `Station` (il motore usa la radio solo se e' libera); in Voce standard la radio esce a R10/R11 **solo a voce ferma** e la voce vince sempre (§6). Non c'e' ancora un arbitro con priorita' fra messaggi e BEACON di posizione. |
| 6 | Cosa mostra l'app | **Fatto in v24:** «inviato» = trasmesso, «consegnato» = ACK; il CQ si ferma a «inviato». «Al nodo» per il via nodo: non fatto. |
| 7 | Compatibilita' con i firmware vecchi | **Fatto:** l'app, se la scheda risponde «comando non valido», rimanda il testo come oggetto (una volta). I frame MSG non li capisce nessuno dei firmware vecchi. |

## 6. Come cambia la scelta della modalita' di invio (riassunto per chi legge solo questo)
| Cosa si manda | Prima (fino al 21/12/2026) | Adesso (dal 22/12/2026) |
|---|---|---|
| Testo fino a 140 byte UTF-8 (150 ASCII con la spunta MeshCom) | oggetto di tipo 0: avviso a R5, HELLO R10, negoziazione, dati, conferma (23-132 s) | **pacchetto MSG autonomo**: 2 copie a R10, poi a R5 e R10, ACK del destinatario; nessuna sessione |
| Testo piu' lungo (fino a 1 kB) | oggetto | oggetto (invariato) |
| Immagini, file, vocali | oggetto | oggetto (invariato) |
| CQ di testo | CQ di gruppo con ricerca (53-104 s) | **MSG a «CQ»**: 2 copie per gradino, nessun ACK, nessun elenco di partecipanti |
| Mobile in Voce standard | errore «scheda in voce» o richiesta in voce | **il messaggio parte comunque**: a voce ferma la radio esce a R10/R11, aspetta 0,1 s di sicurezza, trasmette e ascolta l'ACK; il PTT o la voce in arrivo la riportano subito a R5 |
| Mobile in Voce diretta | errore «scheda in voce» | invariato: errore 10 |

**Chi decide la modalita':** l'app, in base a lunghezza e tipo (`chat.js`, `nextSend`): testo corto → `inviaMsg` (C_MSG_SEND); altrimenti `invia`/`inviaOggetto` (C_BEGIN). Se la scheda e' di un firmware vecchio, ripiego sull'oggetto.
**Tempi attesi (simulatore, cambio di gradino 60 ms):** diretto fra due mobili in Dati (prima copia a R10): **ACK dopo circa 4,0 s**; verso un destinatario in Voce la prima copia a R10 non si sente e il messaggio costa circa 2,5 s in piu' la prima volta, poi la memoria «come ti ho sentito» lo manda subito a R5 (contro 23-132 s della sessione dati). **Misure sulle schede (23/12/2026, mittente e destinatario probabilmente in Voce, prima copia ancora a R5 col firmware di allora):** ACK in 1-2 s. Misura con l'ordine R10-R5: **da fare**.

## 7. Tempo di cambio gradino e RAM (misure dai log dell'autore e calcolo, 22/12/2026)
- Riconfigurare il modem SX1278 costa **circa 25-30 ms** (limite superiore dai log `[misura] ciclo`), bloccanti e senza ascolto; il BEACON a R10 blocca il giro per **1273 ms**. Dopo ogni cambio la scheda aspetta **0,10 s di sicurezza** (`kMsgSwitchGuardS` nella `Station`, `kMsgSwitchMs` nella voce). Il log `[gradino]` ora scrive «modem riconfigurato in N ms»: il numero vero arrivera' dalla prossima prova. Dettaglio in `docs/stato-sessione.md`.
- Il motore pesa **3632 byte**: in Dati 2,7 % dei 134 kB liberi; in Voce standard circa il 5 % dei ~70 kB che restano (stima).
- Una radio a meta' duplex non sente l'ACK mentre trasmette la seconda copia: per questo, dopo la **prima** copia di un diretto, si ascolta subito l'ACK e la seconda copia parte solo se non arriva (difetto trovato dal simulatore).

## 8. Cosa e' provato e cosa no
- **Provato su schede dall'autore (23/12/2026, ~07:16-07:17, riferito dall'autore con il diario dell'app; non c'e' il log della scheda):** **3 messaggi diretti** a IZ5FSN (5, 4 e 10 byte) dall'app Chat v24 con il telefono in movimento (GPS): ogni messaggio e' stato preso in carico, «trasmesso» e **«CONSEGNATO» con ACK dopo circa 1 s**, con **gradini sentiti = 1 (solo R5)**, RSSI da -28 a -29 dBm, SNR 9-10. L'autore: «funzionano e sono rapidissimi» (contro 23-132 s della sessione dati). **Non si sa dal diario** in che modo (Dati o Voce) fossero le due schede: il gradino R5 fa pensare che il destinatario ascoltasse a R5, ma non e' scritto; **non provati** CQ, ritentativi, R10/R11, spunta MeshCom, ricezione sul telefono, Voce con uscita a R10, tempi di cambio gradino, RAM.
- **Provato sul PC:** formato (Python = C++, 1052 controlli), motore (32), motore dentro la `Station` nel mondo simulato (18), ponte Bluetooth (157 nel file di prova del ponte), pagina dell'app senza Internet (compresa la spunta MeshCom), compilazione di tutti i firmware e dell'APK in CI.
- **NON provato:** nulla su schede e su telefono: ne' diretto, ne' CQ, ne' voce standard con l'uscita a R10, ne' i tempi veri di cambio gradino, ne' la RAM libera in Voce (il firmware ora stampa la riga per misurarla).
- **Non fatto:** via nodo e CQ ripetuto dal nodo, arbitro con priorita' fra messaggi e BEACON, destinatario che risponde da un'altra mobile in Voce diretta, **invio sulla rete MeshCom (§9)**.

## 9. Obiettivo futuro: gli stessi messaggi sulla rete MeshCom
Il messaggio della chat e' stato progettato perche' **la stessa chat possa mandare un testo anche su MeshCom con una spunta**, recuperando il lavoro della v2 (`third_party/VoLoRa-v2/docs/meshcom-testo.md`, provato in aria l'11/11/2026): escursione a tempo a 433,175 MHz, SF11/BW250/CR4-6/sync 0x2B, frame MeshCom `:` con ID a 32 bit, destinatario (gruppo, nominativo-SSID o `*`), testo, FCS a 16 bit, firma automatica, ascolto e risposta `ackNNN`.
- **Gia' pronto:** il **bit 4 dei flag** di MSG («modo compatibile MeshCom»): il testo e' ASCII stampabile, 1-150 caratteri, senza graffe, cioe' esattamente cio' che MeshCom accetta; l'app ha la spunta e controlla il formato prima dell'invio.
- **Da fare (nell'ordine suggerito):** (1) copiare `meshcom_frame.h` e `text_template` dalla v2 con le stesse prove contro frame veri; (2) un solo meccanismo di «escursione» (cambio parametri a caldo, controllo canale, un invio, ascolto, **ritorno garantito** a R10/R5), gia' abbozzato per LoRa APRS; (3) decidere chi trasmette su MeshCom (mobile, nodo o entrambi) e il destinatario MeshCom di un CQ (`*`?); (4) la firma («Inviato da dispositivo VoLoRa») si somma ai 150 caratteri o li include?; (5) la ricezione dei testi MeshCom nella chat; (6) prove su schede con un nodo MeshCom vero. Ognuno va deciso con l'autore, uno alla volta.
- **Regole ferme:** solo il TESTO; la voce su MeshCom resta nel repository privato `voce-su-meshcom`. L'infrastruttura v2 non si modifica. Dettaglio e punti aperti: [meshcom-v3.md](meshcom-v3.md) §9.

## 10. Via nodo: la logica decisa il 23/12/2026 e i punti ancora aperti
**Decisione dell'autore (23/12/2026): ogni messaggio parte per primo a R10, poi R5, con R11 di riserva** (ordine implementato nel motore). Motivo: cosi' la **logica del via nodo e' gia' pronta** e non andra' cambiata. Il nodo a riposo ascolta a R10 e decodifica il messaggio senza problemi; se e' in voce ascolta R5 e sente la seconda copia.
**Il nodo, ricevuto il messaggio, inverte l'ordine verso il destinatario:** prima **R5** (le mobili stanno per lo piu' a R5, in Voce), poi **R10**, **R11 di riserva** (una mobile in Dati sta a R11 un blocco su quattro, calendario R10-R11-R10-R10).
**Punti aperti (da decidere uno alla volta, nessun codice del nodo scritto):**
1. **Piu' nodi che sentono lo stesso messaggio:** serve un bit **«ripetuto da un nodo»** nei flag (i bit 5-7 sono liberi; un frame con quel bit non si inoltra mai) e un ritardo di elezione come nella voce standard, altrimenti due nodi inoltrano due volte e collidono.
2. **Chi manda l'ACK:** ipotesi in due passi: il nodo conferma «preso in carico» al mittente (l'app mostra «al nodo»), poi, quando il destinatario conferma al nodo, il nodo manda la conferma finale («consegnato»); il destinatario puo' essere fuori portata dal mittente.
3. **Arbitro del nodo:** il nodo a riposo che passa a R5 per inoltrare deve rispettare la regola «la voce vince» e l'arbitro voce/dati (`ascolto-gradini-turni-v3.md`).
4. **Il nodo conosce gia' dove ascolta il destinatario?** La rubrica dei sentiti (10 minuti) puo' dire se e' stato sentito a R5 o a R10 e saltare il gradino inutile.

## 11. Le TRE SPUNTE: la doppia spunta e' «il telefono del destinatario l'ha ricevuto» (DECISO il 25/12/2026, scritto e provato SOLO sul PC)
**Perche':** il 25/12/2026 l'autore ha visto la doppia spunta senza che il messaggio comparisse (telefono del destinatario in aggiornamento): la spunta diceva solo «la radio del destinatario ha risposto». Richiesta dell'autore: la doppia spunta deve voler dire che il **telefono** l'ha ricevuto.
- **Tre livelli:** **1 spunta grigia** = trasmesso; **1 spunta verde** = la scheda del destinatario ha il messaggio (e' il vecchio «consegnato», primo ACK); **2 spunte verdi** = il telefono del destinatario l'ha salvato (secondo ACK). Se il telefono non si collega, resta a una spunta verde con la scritta «alla scheda del destinatario»: non e' un fallimento.
- **Protocollo:** `MSG_ACK 14/16` (18 byte, invariato). Il byte dei gradini sentiti ha il **bit 3 = telefono** (`heard | 8`); i bit 4-7 restano a zero. Un decodificatore vecchio rifiuta il frame col bit 3 (byte > 7): il mittente vecchio non vede il secondo ACK e non si rompe niente.
- **Ricevente (`msg_engine.h`):** il primo ACK parte subito come prima (ferma le copie). Quando l'app conferma di aver salvato il messaggio (`C_MSG_RX_ACK`, vedi `docs/ble-telefono.md`) la scheda manda il secondo ACK, con gli stessi gradini, RSSI e SNR, **ripetuto 2 volte a 8 s** (il mittente potrebbe non ascoltare in quel momento); se la conferma arriva prima del primo ACK i due si fondono in uno solo con il bit 3. Se il mittente rimanda una copia, il nuovo ACK porta gia' il bit 3.
- **Mittente:** dopo il primo ACK tiene l'elenco dei messaggi in attesa del secondo ACK (4, per **30 minuti**); quando arriva emette `E_MSG_STATE` tipo 4. Il Java tiene il legame identificativo -> messaggio dell'app su file (`msgtel.txt`), cosi' la conferma arriva anche se l'app si e' chiusa o aggiornata nel frattempo (`telfatti.txt`, letto dalla pagina all'avvio e a ogni evento).
- **Immagini e file (25/12/2026, stesso giorno):** una spunta verde alla consegna alla scheda, **due verdi quando il telefono del destinatario ha salvato l'oggetto**. Il destinatario manda, quando l'app conferma (`C_RX_ACK`), il frame **`OBJ_PHONE 14/17`** (18 byte: chi conferma 6, a chi 6, **CRC32 dell'oggetto** 4) in **2 copie a R10**; la scheda del mittente non ricorda niente: lo gira all'app con `E_OBJ_PHONE 0x9D` e l'app lo abbina dal nominativo e dal CRC (file `objtel.txt`, 30 minuti, anche se l'app si e' chiusa). **Niente per i CQ di gruppo.** Il mittente deve ascoltare a R10 subito dopo il trasferimento (in Dati lo fa); se torna in Voce prima, perde il frame e resta a una spunta. Provato solo sul PC (`test_live` 200, `test_msg_engine` §2h, `test_msg_frame.py`).
- **Limiti da dire:** (1) il secondo ACK e' un frame in piu' in aria, non misurato; (2) se il mittente nel frattempo cambia modo/gradino puo' non sentirlo (si ripete 2 volte; il bit torna anche sui duplicati); (3) mai provato su schede.

## 12. Via nodo: decisioni del 25/12/2026 (scritto sul PC; il nodo che gira i messaggi NON c'e' ancora)
- **Primo passo (richiesta dell'autore): il nodo si sceglie A MANO** (campo «Via nodo» sotto la chat, come per le immagini); poi, in un secondo tempo, il passaggio automatico dopo i primi ritentativi senza risposta.
- **I messaggi CQ vanno ASSOLUTAMENTE anche via nodo** (decisione dell'autore 25/12/2026; prima il formato lo vietava): un CQ via nodo e' un MSG a «CQ» con il bit «via nodo» e il nodo nel frame, **senza ACK**; il nodo lo **ridistribuisce** (e, per l'instradamento, lo manda anche al reflector). `encMsg`/`decodeMsg` e `tools/frame_mesh.py` ora lo ammettono; un CQ con ACK resta vietato.
- **Interfaccia (mockup `docs/mockup-via-nodo-v3.html`):** sotto la chat «Invio: Diretto / Via nodo» con il campo del nodo (suggerimenti dai nodi sentiti), anche nella chat CQ; la spunta «compatibile MeshCom» passa nel menu ⋮, sezione **«MeshCom»** (futura configurazione dell'escursione MeshCom).
- **Fatto sul PC:** `Engine::submit(..., via)`, `C_MSG_SEND` con flag bit 1 + `[lunghezza nodo, nodo]` in coda, `Incoming::hasVia/via`. **Non fatto:** l'interfaccia dell'app, il lato nodo (ricezione del messaggio con il suo nominativo nel campo nodo, ordine inverso R5/R10/R11, bit «ripetuto», conferme al mittente, inoltro al reflector con `REFL_INOLTRO`).

## 13. Via nodo: il MOTORE NEL NODO (25/12/2026, scritto e provato SOLO sul PC)
**Fatto:** il motore dei messaggi (`msg_engine.h`) ha il **ruolo nodo** (`setRelay`), attaccato alla radio dei dati del nodo (`NodeData::enableMessages`, acceso in `main_nodo.cpp`):
- riceve un MSG con campo nodo = il suo nominativo (e destinatario diverso); **dedupe** come le mobili (stesso mittente, identificativo e testo);
- manda al mittente il **«preso in carico»** (un MSG_ACK dal nodo, stato `Node` = tipo **5** di `E_MSG_STATE`);
- **ripete** il messaggio con il mittente ORIGINALE, **senza campo nodo** e con il bit **«ripetuto»** (bit 5 dei flag, `kMsgFRelayed`): nessun altro nodo lo ripete mai; ordine rovesciato **R5, R10** (+R11 dal 3° tentativo), due copie per gradino, ritentativi a scalare;
- **gira al mittente gli ACK del destinatario** (anche il secondo, del telefono), sul gradino su cui ha sentito il mittente;
- un **CQ via nodo** si ridistribuisce senza ACK;
- il mittente, avuto il «preso in carico», **smette di ritentare** e aspetta l'ACK girato (30 min); l'app mostra «al nodo X» e poi «consegnato».
**Prove:** `tests/test_msg_relay.cpp` (mittente, nodo, destinatario su una radio simulata, mittente e destinatario fuori portata fra loro), `tests/test_node_data.cpp` (motore del nodo sulla radio vera del mezzo). `make test` 69 file; frame MSG con il bit ripetuto in `tools/frame_mesh.py` e nei vettori.
**Correzione e seguito (25/12/2026, richiesta dell'autore):** il nodo non e' mai «in modo Dati» stabilmente: a riposo sta a R10 (nel codice `Mode::Data` e' solo il nome della configurazione a R10), con il risveglio voce passa a R5 per la tenuta. Il motore lavora in **entrambe**: **a riposo a R10** con la radio dei dati (tutti i gradini R5/R10/R11); **in voce a R5** (`NodeRadio::VoiceMsgAir`) riceve i MSG/MSG_ACK dal ripetitore (`onOtherFrame`), trasmette **solo a R5 e solo a voce ferma e a canale libero** (`Repeater::sendOther`), **non esce mai da R5** durante la tenuta (`Air::supports`: le copie a R10/R11 le fa a riposo). Prova: `test_node_radio.cpp` `messagesInVoice` (A manda a C via nodo in voce: «preso in carico», ripetizione a R5 con bit ripetuto, ACK girato).
**Limiti dichiarati:** l'arbitro voce/dati e la macchina del riposo non sono interpellati per la ripetizione a R10 dal riposo (la stazione dati cambia gradino da sola, `msgSwitchTo`); il nodo non sa dove ascolta il destinatario (rubrica); niente inoltro al reflector (instradamento verso Internet) ne' lista dei nodi in radio. **Mai provato su schede.**

## 14. Il caso «vicino al nodo / lontano dal nodo» e l'instradamento verso il reflector (ragionamento del 25/12/2026)

### 14.1 Caso: IU5HJU vicino al nodo, IZ5FSN lontana e sentita dal nodo SOLO a R10
Domanda dell'autore: il messaggio puo' essere consegnato? **Si', a una condizione sulla scheda di IZ5FSN.** Percorso come e' scritto nel codice (provato sul PC, non su schede):
1. IU5HJU manda il messaggio via nodo; il nodo lo sente (anche una sola copia, R10 o R5 basta).
2. Il nodo risponde subito **«preso in carico»** (stato `Node`, tipo 5): da qui il mittente smette di ritentare, ritenta il nodo.
3. Il nodo ripete a IZ5FSN con le copie **intercalate R5, R10, R5, R10** (dal 3° tentativo anche R11): la copia a R5 non arriva, quella a R10 esce 2-3 s dopo (R10, SF12/125 kHz, e' molto piu' sensibile di R5).
4. IZ5FSN risponde con l'ACK sul gradino dove ha sentito (R10); il nodo, in ascolto a R10 dopo la copia, lo sente e lo **gira a IU5HJU** sul gradino dove aveva sentito lui (R5): «consegnato».
**La condizione:** la scheda di IZ5FSN deve ASCOLTARE a R10, cioe' essere in **Dati** (ascolta R10, e R11 un blocco su quattro). Una mobile in **Voce** ascolta solo R5: se e' lontana dal nodo non sente la copia a R5 e non ha la radio a R10 (non e' un problema di portata). Il nodo ritenta a scalare (10 s, 30 s, 2 min, 10 min) per circa 12 minuti, poi «non consegnato».
**Nodo sveglio in voce (tenuta 40 s a R5):** non esce da R5, quindi le copie a R10 aspettano; i ritentativi ricalcolano il piano e, tornato il nodo a riposo a R10, le copie a R10 partono: arriva, con ritardo.
**Miglioria possibile (non fatta):** il nodo non ricorda dove ascolta IZ5FSN; potrebbe impararlo dai beacon (sentita solo a R10) e saltare R5.

### 14.2 Instradamento verso il reflector (CORRETTO il 25/12/2026 su indicazione dell'autore) — fatto sul PC per il TESTO, non su schede
**Errore della prima versione (mio):** il nodo mandava il messaggio al reflector una sola volta, aspettava 90 s, e il reflector sapeva dove sta una stazione solo dalla rubrica a **10 minuti**. Una mobile in ascolto, ferma, trasmette un beacon ogni 10 minuti: usciva dalla rubrica quando stava per tornare, e IU5HJU->OK8GG (Praga, sotto OK8GG/N) arrivava dopo 10 minuti o mai. **Principio dell'autore: se il destinatario non e' sotto il mio nodo, Internet e' il caso piu' semplice e va usato SUBITO.** (Analogia indicata dall'autore: e' il **routing** del D-STAR di ICOM, dove si ricorda l'ultimo ripetitore che ha sentito un nominativo.)
**Come funziona ora (testo):**
1. **Reflector: memoria a 24 ore** (`reflector/memoria.patch`): oltre alla rubrica fresca (10 minuti) ricorda **l'ultimo nodo che ha sentito ogni stazione per 24 ore** (fino a 2048 stazioni). Un INOLTRO per una stazione che la rubrica fresca non ha va a quel nodo, se e' collegato ora, e l'**ESITO e' 3 «consegnato vecchio»** (0 = rubrica fresca; 1 = non trovata, 2 = rifiutata). Oltre le 24 ore: non trovata. **Vale anche per gli oggetti** (immagini, file, vocale), che usano lo stesso instradamento.
2. **Nodo di origine:** preso in carico il messaggio, se **non ha sentito il destinatario negli ultimi 10 minuti** lo manda **subito** al reflector (INOLTRO con il MSG dentro, mittente originale, bit «ripetuto») **e in parallelo** ripete in radio (R5, R10, R11): **nessuna attesa di esiti o di ACK**.
3. **A ogni ritentativo** (10 s, 30 s, 2 min, 10 min) il nodo **riprova anche via Internet** (nel frattempo un nodo puo' aver sentito il destinatario).
4. **Nodo di destinazione** (`NodeNet` -> `Engine::onNetMsg`): ripete il MSG in radio al destinatario; l'ACK del destinatario torna al nodo di origine con un altro INOLTRO; il nodo di origine lo gira al mittente in radio (anche il secondo ACK, del telefono).
**Percorso IU5HJU -> OK8GG:** IU5HJU invia via IU5HJU/N; il nodo conferma «preso in carico»; manda subito al reflector, che lo da' a OK8GG/N (l'ultimo che ha sentito OK8GG); OK8GG/N lo trasmette a OK8GG (R5, R10, R11 con ritentativi); l'ACK torna per la stessa strada; IU5HJU vede «consegnato» e poi il telefono.
**Prove:** `reflector/tests/test_reflector_v3.cpp` (`testMemoria24Ore`: rubrica fresca -> 0, dopo 10 minuti -> 3 e la busta arriva, dopo 25 ore -> non trovata; i due vecchi controlli «scade dopo 10 minuti» e «eta' 18 ore» sono stati cambiati: ora danno ESITO 3), `tests/test_msg_relay.cpp` (due nodi con rete finta; il primo invio al reflector e' immediato; a ogni ritentativo ne parte un altro).
**Non fatto:** **l'eta' dell'informazione non e' ancora mostrata a IU5HJU** (l'ESITO 3 non arriva ancora all'app); CQ via rete; stessa rete = stesso reflector (nessun ponte fra reflector diversi); prova col vero reflector; schede.

### 14.3 Gli OGGETTI (immagini, file, messaggio vocale): mezzo lavoro era gia' fatto (25/12/2026)
**Correzione:** nel punto precedente avevo scritto che per gli oggetti mancavano i ritentativi e la SD. **Non e' vero, l'avevo dedotto senza leggere il codice:** il nodo tiene ogni oggetto ricevuto sulla SD (`/oggetti/<id>.bin`, `node_data.h`, `sd_layout.h`), l'archivio (`node_store.h`) lo ritenta **subito, poi 6 volte ogni 10 minuti, poi a intervalli raddoppiati fino a una volta al giorno, fino a 7 giorni**, e al ritorno di Internet o quando il destinatario si fa sentire; l'inoltro fra nodi e' il protocollo NOBJ dentro la busta INOLTRO (`node_net.h`, ripresa, finestra di 4 frame), con avviso di consegna al mittente (`docs/guida-nodo-v3.md`, `docs/invii-v3-quadro.md`).
**Cosa e' cambiato oggi, e solo questo** (`node_shell.h`, `Action::TryForward`): l'ordine. Prima, per un destinatario non sentito, il nodo lo **chiamava in radio per primo** (avviso a R5 ~20 s e a R10 ~45 s, decisione del 13/12/2026) e solo dopo, senza risposta, provava l'altro nodo via reflector. Per OK8GG a Praga questo ritardava Internet di circa un minuto a ogni tentativo. **Ora, con Internet e se il destinatario non e' fra i sentiti, l'inoltro al reflector parte per primo** (che grazie alla memoria a 24 ore sa quale nodo l'ha sentita); se il reflector risponde «non trovata» o l'inoltro fallisce, il nodo **la chiama in radio come prima**; nello stesso tentativo non si riprova Internet. Senza Internet, o per un oggetto «solo radio» (opzione 11), resta tutto com'era. Un destinatario **sentito** dal nodo si chiama in radio come prima.
**Prove:** `test_node_shell.cpp` (punto 7 e 7b riscritti: Internet per primo, poi la chiamata; senza Internet la chiamata come prima), `test_node_net.py` e `test_nodo_finto.py` col vero reflector (verdi), `make test`. **Non provato su schede.**
**Da verificare / non toccato:** il nodo di destinazione che riceve l'oggetto dalla rete lo gestisce come prima (lo ritenta in radio con lo stesso archivio, `inbound`); l'ESITO 3 non e' un fallimento per l'inoltro degli oggetti; l'eta' dell'informazione non arriva ne' all'app ne' alla pagina del nodo.

