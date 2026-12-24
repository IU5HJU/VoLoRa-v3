# Lista dei nodi alla mobile (STUDIO, 25/12/2026)

Idea dell'autore: la mobile non sa quale nodo ha vicino. Il nodo, che e' collegato al reflector, conosce i nodi collegati (nominativo, frequenza, posizione) e li manda alla mobile **a richiesta** (tasto «Cerca nodi» nell'app, i **6 piu' vicini**). Cosi' l'operatore vede se e' sotto la copertura di un nodo e puo' provare un invio (testo, vocale, immagine) anche fuori portata per la voce.

## Decisioni dell'autore (25/12/2026)
- A richiesta, non a cadenza: meno tempo in aria. Tasto a mano nell'app.
- Il messaggio segue le regole dei messaggi: copie intercalate R10 / R5 (la scheda puo' essere in Voce o in Dati).
- **Strada A: frame nuovo nel collegamento col reflector** (non il `/status.json` via HTTP).
- **Il campo «nodo» dell'invio resta LIBERO**: la lista suggerisce soltanto; per un nodo lontano (cima di una montagna) si scrive a mano.
- **La lista si tiene nella SD del nodo** (cartella `/nodi/`), sempre disponibile in RAM; senza SD solo in RAM.
- Messaggi di servizio nascosti in chat: PRONTO (fatto), richiesta e lista dei nodi (da fare).

## Fatto (solo sul PC)
**Reflector, `reflector/nodi.patch`:** `REFL_NODI_RICHIESTA` (85, nodo V3 → reflector, `[0x3E,85]`) e `REFL_NODI` (86, reflector → nodo): `[0x3E,86,totale frame,indice,quanti,voci…]`, voce da 18 byte: nominativo compatto (6), frequenza kHz (3), latitudine e longitudine E7 (4+4, `0x80000000` = non dichiarata), flag (bit 0 = nodo V3). Solo collegamenti attivi con nominativo valido, mai chi chiede; al massimo 48 nodi, 12 per frame. Un client v2 non puo' chiedere; limiti di velocita' come gli altri frame V3. Prova: `testNodi` in `reflector/tests/test_reflector_v3.cpp`.

**Nodo (solo PC):** `refl_client.h` (frame 85 e 86, `sendNodiRichiesta`, evento `GotNodi`), `node_list.h` (lista completa solo quando arrivano TUTTI i frame, salvataggio nel file della SD tramite `Store` e rilettura all'avvio, i K piu' vicini per distanza, senza posizione in fondo), `tests/test_node_list.cpp`. **Provato contro il vero reflector C++** (`tests/interop/test_refl_client.py`). Difetto trovato dalla prova vera: in `clients.conf` il nome ha un'etichetta dopo il nominativo («IK5PWR/N nodoB») e `packCall` falliva: il reflector ora prende solo il primo pezzo.

## Da fare
1. ~~Nodo: richiesta periodica~~ **fatta (25/12/2026):** `NodeNet::nodiPump` chiede la lista 5 s dopo il collegamento, ogni 30 s finche' non e' completa, poi ogni 10 minuti; `setNodiStore` rilegge la lista all'avvio. `main_nodo.cpp` ha `SdNodi` (file `/nodi/lista.txt`, `sd_layout.h`): **compilato dalla CI, mai su scheda.** Provata sul PC con due nodi veri contro il reflector C++ (`test_node_net.py`).
2. Radio: frame «richiesta nodi» (mobile → nodo) e «nodi» (nodo → mobile, i 6 piu' vicini), copie intercalate R10/R5, bit «ripetuto» per non rispondere in due.
3. Ponte Bluetooth e app: tasto «Cerca nodi», elenco con distanza e frequenza, suggerimenti nel campo «Via nodo» (campo libero).
4. Prova interop con il vero reflector (come `test_nodo_info.py`), poi su schede.

## Fatto il 25/12/2026: la lista viaggia come MESSAGGIO (strada 1), solo PC
- **Richiesta:** MSG alla destinazione riservata **«NODI»** (`mesh::isNodiCall`), senza ACK, senza nodo, senza bit «ripetuto» (come un CQ). Solo i **nodi** la raccolgono (`Engine::takeNodiRequest`); le mobili la ignorano e non finisce mai in una chat. Dedupe delle copie.
- **Risposta:** il nodo manda alla mobile un MSG **con ACK**, testo compatibile ASCII **`NODI CALL FREQ_KHZ LOCATORE8;CALL FREQ LOC;...`** (al massimo 6 nodi e 150 caratteri; `-` = posizione non dichiarata), i **piu' vicini alla posizione della mobile** (dal blocco posizione della richiesta), **compreso il nodo stesso** (`List::setSelf`). Tutti i messaggi del nodo escono con l'ordine rovesciato **R5, R10, R11**. Codice: `node_list.h` (`encodeText`, `parseText`, `toLocator8`), `NodeRadio::answerNodi`, `NetLink::nodesPtr`.
- **App:** il messaggio «NODI ...» **non va in chat**: `ChatBleService.msgRx` lo salva (`nodi.txt`), lo conferma (`C_MSG_RX_ACK`) e lo scrive nel diario. Menu ⋮ → **«Nodi vicini»**: tasto «Chiedi ai nodi», elenco con nominativo, frequenza, locatore e distanza; toccando un nodo lo mette nel campo «Via nodo» (che **resta libero**); i nodi della lista sono anche i suggerimenti del campo.
- **Prove:** `tests/test_nodi_msg.cpp` (testo, richiesta, risposta, ordine R5), `make test` 70 file, `run_offline.js` (finestra «Nodi vicini»).
- **Non fatto / non provato:** niente su schede; la richiesta arriva al nodo a riposo a R10 e, in voce, a R5 (la risposta in voce esce solo a R5); se il nodo non ha ancora la lista dal reflector risponde con se' stesso; lista vecchia riletta dalla SD senza eta'.

