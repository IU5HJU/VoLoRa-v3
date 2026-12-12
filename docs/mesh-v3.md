# Mesh V3: beacon, polling, ripetizione e ricezione da più stazioni (bozza)

> **Stato (23/11/2026): bozza di progetto, non implementata, non provata né sul simulatore né sulle schede.** Descrive la logica voluta dal responsabile del progetto (IU5HJU) e ci aggiunge numeri **calcolati** e punti da decidere. Le sole misure su schede vere che toccano questo documento sono quelle della prima prova a due T3 ([misure](misure/2026-11-22-iu5hju-t3-t3-l4-banco.md)).
> **Regola di progetto da rileggere:** nominativo, rapporto di segnale e posizione (locatore o GPS assoluta) sono elementi fissi e si trasmettono sempre: [regole-radioamatoriali.md](regole-radioamatoriali.md). Non si tratta nessuna privacy.

## 1. La logica voluta (appunti dell'autore)
1. **Ascolto nel modo di massima portata.** Ogni periferica V3, quando è in ascolto, sta nel modo radio di portata più estrema.
2. **Beacon ciclico con il solo nominativo.** Ogni tanto la periferica trasmette un beacon fatto **solo dal nominativo**. Chi lo sente sa chi è in portata radio e può tentare un collegamento. Il primo contatto può essere il solo nominativo (è lecito: vedi la regola).
3. **Protocollo anti collisione.** Le periferiche mitigano la trasmissione contemporanea.
4. **Polling verso il destinatario.** Quando l'operatore inserisce il nominativo del destinatario di un testo o di un'immagine, la periferica avvia un tentativo di polling con la stazione di quel nominativo, per capire se ci sono le condizioni per inviare il contenuto (regole da sviluppare a protocollo maturo).
5. **Scambio completo quando serve.** Dopo che le due stazioni si sono ascoltate con il solo nominativo, si scambiano **nominativo, rapporto di segnale e posizione** (GPS assoluta o locatore).
6. **Percorso diretto se le condizioni di portata sono accettabili.** La trasmissione ha luogo.
7. **Altrimenti via stazione terza, in stile mesh.** Più stazioni possono ripetere **contemporaneamente**, cioè far parte dello stesso gruppo di ripetitori (a turni sullo stesso canale: vedi il punto 8b).
8. **La ricevente ricostruisce da più fonti.** Riceve e identifica ogni singolo pacchetto che manca all'immagine e costruisce l'immagine con pacchetti che arrivano anche da stazioni diverse.

## 2. Livelli del collegamento
| Livello | Cosa si scambia | Quando |
|---|---|---|
| **0 - beacon** | solo nominativo | ciclicamente, da tutti |
| **1 - polling** | nominativo del destinatario, nominativo del mittente | quando l'operatore sceglie un destinatario |
| **2 - scambio** | nominativi, **rapporto di segnale** (RSSI e SNR misurati), **posizione** (GPS o locatore), capacità (gradini ammessi, memoria) | dopo che le due stazioni si sono ascoltate |
| **3 - trasferimento** | testo o immagine a pezzi, con le regole del [protocollo immagini](protocollo-immagini.md) | se le condizioni lo permettono (diretto) o via ripetitori |

**Ogni collegamento** (ogni trasferimento) contiene, almeno una volta, nominativo, rapporto e posizione: non esistono trasferimenti senza posizione.

## 3. Il beacon: quanto costa
Beacon di **7 byte**: tipo (1 byte) più nominativo compresso a 6 bit per carattere, 8 caratteri (6 byte). Per confronto, il beacon con la posizione (7 byte in più, come nel formato della v2) ne ha 14. Numeri **calcolati** con [`tools/mesh_beacon.py`](../tools/mesh_beacon.py).

Tempo in aria del beacon (CR 4/5, preambolo 8, intestazione esplicita, CRC), secondi

| byte | contenuto | R10 | R11 | R12 | R13 | R14 |
|---|---|---|---|---|---|---|
| 7 | solo nominativo (compresso) | 1.0 | 2.0 | 4.0 | 7.9 | 15.9 |
| 14 | nominativo + posizione | 1.2 | 2.3 | 4.6 | 9.3 | 18.5 |

**Togliere la posizione dal beacon fa risparmiare solo circa il 14 %**: a questi gradini una parte fissa (il preambolo, circa il **40 %** del totale per un beacon così corto) non dipende dai byte. Il tempo si recupera meglio con altre tre leve:

Beacon da 7 byte: quanto pesa la parte fissa e cosa fa risparmiare l'intestazione implicita, senza CRC, preambolo di 6 simboli

| gradino | totale | di cui preambolo | a lunghezza fissa | risparmio |
|---|---|---|---|---|
| R10 | 1.0 s | 0.4 s (40 %) | 0.8 s | 23 % |
| R11 | 2.0 s | 0.8 s (40 %) | 1.5 s | 23 % |
| R12 | 4.0 s | 1.6 s (40 %) | 3.0 s | 23 % |
| R13 | 7.9 s | 3.2 s (40 %) | 6.1 s | 23 % |
| R14 | 15.9 s | 6.4 s (40 %) | 12.2 s | 23 % |

1. **Beacon a lunghezza fissa** (intestazione implicita, senza CRC, preambolo di 6 simboli): circa **-23 %**.
2. **Beacon meno frequenti**, e adattivi: più rari se i vicini sono tanti o il canale è occupato, più frequenti se sono pochi.
3. **Un gradino di ascolto meno estremo.** Il beacon a R14 dura 16 s, a R12 4 s, a R10 1 s: è la leva più forte (vedi il punto 4).

Beacon solo nominativo (7 byte), un beacon ogni 10 minuti: probabilita' di arrivare senza collisione

| stazioni | R10 (senza / con slot) | R12 (senza / con slot) | R14 (senza / con slot) |
|---|---|---|---|
| 10 | 97 % / 98 % | 88 % / 94 % | 59 % / 77 % |
| 20 | 94 % / 97 % | 77 % / 88 % | 35 % / 59 % |
| 50 | 85 % / 92 % | 52 % / 72 % | 7 % / 27 % |
| 100 | 72 % / 85 % | 27 % / 52 % | 1 % / 7 % |

"Con slot" = trasmissioni sincronizzate dall'orologio (basta un'ora esatta entro 1 secondo, vedi [applicazione.md](applicazione.md)): ogni stazione trasmette nel proprio slot, calcolato dal nominativo.

## 4. Il "modo di massima portata": i vincoli veri
1. **R14 (banda 7,8 kHz) a 100 stazioni è inutilizzabile** (1 % senza coordinamento, 7 % con slot) e a 50 sta al 7-27 %. Il canale si riempie da solo.
2. **L'errore di frequenza fra due schede è un problema vero nei gradini stretti.** Fra le due T3 abbiamo **misurato circa 1,55 kHz (3,6 ppm)**, cioè il 20 % di una banda da 7,8 kHz e il 10 % di 15,6 kHz. Le T3 non hanno il TCXO: senza correzione automatica della frequenza (usando l'errore misurato sul beacon) due T3 potrebbero **non sentirsi a R13-R14**. Da misurare prima di fissare il gradino di ascolto.
3. **Il ricevitore ascolta un modo alla volta.** Se tutti ascoltano a R14, ogni primo contatto è a R14 (frame da decine di secondi): il polling iniziale è lento e il passaggio a modi più veloci va progettato (per esempio nel beacon o nel primo scambio, il gradino a cui "mi senti bene").
4. **Scelta da fare dopo le misure:** gradino di ascolto fisso (R12 o R10, più veloce e con meno collisioni) oppure R14 solo dove i vicini sono pochi (gradino adattivo, annunciato nel beacon).

## 5. Anti collisione: strumenti disponibili
Da scegliere e confrontare sul simulatore. **Esito del 23/11/2026:** l'ascolto prima di parlare da solo non basta con i **terminali nascosti** ([terminali-nascosti.md](terminali-nascosti.md)): per beacon e turni si usano gli **slot dall'orologio**. Gli strumenti:
- **Ascolto prima di parlare** (il CAD del chip: rileva un preambolo LoRa in corso) e **ritardo casuale** prima di trasmettere.
- **Slot dall'orologio:** ogni stazione sceglie lo slot dal proprio nominativo (funzione di hash). Serve un'ora esatta entro 1-2 secondi (NTP o GPS: già disponibile nell'applicazione).
- **Intervallo del beacon adattivo** (più lungo con più vicini).
- **Priorità dei frame di controllo** (POLL, risposte) rispetto ai beacon.
- Nessun rilevamento di collisione durante la trasmissione (come in una normale fonia radio): si limita la probabilità e si ritrasmette.

## 6. Polling
1. L'operatore indica il nominativo del destinatario.
2. La periferica trasmette un **POLL** (nominativo mittente, nominativo destinatario) al gradino di ascolto, dopo l'ascolto del canale. Ritenta con attesa crescente (come l'HELLO del protocollo immagini).
3. Il destinatario risponde con il livello 2: **rapporto di segnale** con cui ha sentito il POLL, la sua **posizione** (GPS o locatore) e le sue capacità.
4. Il mittente calcola il **margine** a ogni gradino (come in [protocollo-immagini.md](protocollo-immagini.md)) e decide: **diretto** se c'è un gradino che dà un'attesa accettabile, **via ripetitori** altrimenti.

Se il destinatario non risponde ma si sente di altre stazioni (livello 0), si passa alla ripetizione (punto 7), con le stazioni più vicine per rapporto di segnale come candidate.

## 7. Ripetizione da una o più stazioni
Per quando la portata diretta non basta. Più ripetitori insieme sono voluti. Problemi e soluzioni:
- **Tempesta di rilanci** (tutti rilanciano lo stesso pezzo): ritardo casuale **proporzionale** alla distanza dal destinatario o al margine peggiore, **soppressione** se si sente un'altra stazione che ha già rilanciato quel pezzo, numero massimo di salti (2-3).
- **Chi sceglie i ripetitori.** Le posizioni dei vicini non sono nel beacon (solo nominativo): si conoscono dopo il livello 2. Opzioni: scambio di posizione fra vicini quando serve (scelta **geografica**: rilancia chi è più vicino al destinatario), oppure scelta in base al rapporto di segnale. La posizione è comunque parte fissa dello scambio.
- **Anti loop e duplicati.** Ogni oggetto ha un **identificativo globale** (nominativo di origine più contatore) e un contatore di salti: un pezzo già visto non si rilancia.
- **Memoria dei ripetitori.** Un ripetitore tiene i pezzi finché servono (la T3 ha 520 kB di RAM e nessuna PSRAM; la microSD può servire, vedi [scheda-sd.md](scheda-sd.md)).

## 8. Ricezione da più stazioni
Il [protocollo immagini](protocollo-immagini.md) indirizza i pezzi per posizione e il ricevitore tiene una mappa dei pezzi: **più sorgenti per lo stesso oggetto sono già nel disegno**, a patto di due cambi:
1. **Identificativo di oggetto globale** al posto della sessione casuale a 16 bit fra due sole stazioni.
2. **STATUS in broadcast:** il ricevitore comunica quali pezzi mancano a chiunque ascolti, e ogni stazione che li ha può rispondere. Con più ripetitori è utile evitare le risposte doppie (stesse regole di soppressione).
- **Variante con codici a fontana.** Invece di chiedere i pezzi mancanti, ogni ripetitore trasmette pezzi **codificati** diversi e il ricevitore ricostruisce l'immagine appena ne ha poco più del necessario, **da chiunque arrivino**. Non serve coordinare **chi manda cosa**; il **quando** sì: i ripetitori trasmettono a turni (punto 8b). Costo: codifica e decodifica più pesanti sull'ESP32 e un poco di sovrapposizione. Da valutare sul simulatore contro la ritrasmissione selettiva. **Prima prova (23/11/2026):** il codice a fontana su GF(2) è in [`tools/fontana.py`](../tools/fontana.py); con generazioni di 128 pezzi servono in media **1,6 simboli in più**, anche con perdite del 30-50 % e con più membri (ESI = contatore × M + indice). Non è ancora provato su schede, né misurato il costo di calcolo sull'ESP32.
- **Integrità:** CRC32 dell'oggetto verificato in fondo, indipendente dalla fonte dei pezzi.

## 8b. Gruppo di ripetitori a fontana: protocollo comune e regola "pochi e veloci"
> **Aggiornamento del 30/11/2026:** confronto con gli studi su punto-punto, CQ e linea di stazioni (sovrapposizione dei pezzi, selettiva coordinata, riserva attiva, piano dei turni dal grafo di ascolto): [allineamento-mesh.md](allineamento-mesh.md). Le decisioni di questa pagina restano in vigore finché l'autore non decide.
Appunto dell'autore del 23/11/2026: (1) le stazioni che trasmettono a fontana devono potersi comunicare **un protocollo comune**; (2) è preferibile **meno stazioni ma più veloci**: una stazione in scarsissima portata, che richiederebbe un protocollo molto lento, va **esclusa** per dare priorità a chi si ascolta meglio; (3) nel pacchetto deve esserci l'**informazione** che permette questa scelta.

### Il vincolo fisico (e una correzione al ragionamento precedente)
Su **una frequenza** trasmette una stazione per volta, e il ricevitore ascolta **un gradino per volta**. Quindi i ripetitori di un gruppo trasmettono **a turni** e **allo stesso gradino**. Ne seguono due cose:
- **Più ripetitori non moltiplicano la velocità.** Danno **copertura** e **diversità** (percorsi diversi, un ripetitore che cade non ferma il trasferimento), non più velocità sullo stesso canale. La velocità è quella del **gradino comune**.
- **Il gradino comune è quello del membro più debole.** Un solo ripetitore con collegamento scarso trascina tutti a un gradino lento. È esattamente la regola voluta dall'autore.

Esempio calcolato: cinque candidati, ciascuno con il gradino più veloce a cui ha almeno 6 dB di margine verso il ricevitore (R4, R5, R6, R7 e R10). Velocità netta dell'unico canale (SX1278):

| Stazioni nel gruppo | Gradino comune | Velocità | Rispetto alla migliore |
|---|---|---|---|
| 1 (A) | R4 | 19,99 kbit/s | 100 % |
| 2 (A, B) | R5 | 9,99 kbit/s | 50 % |
| 3 (A, B, C) | R6 | 5,68 kbit/s | 28 % |
| 4 (A, B, C, D) | R7 | 3,18 kbit/s | 16 % |
| 5 (A, B, C, D, E) | R10 | 0,17 kbit/s | **1 %** |

La quinta stazione fa scendere la velocità di **18 volte**. Va esclusa. Anche la seconda e la terza costano molto: per questo la regola deve avere dei **parametri** (punto "Regola di selezione").

### Come si stabilisce il protocollo comune
Quattro passi, tutti con frame del livello 2 (vedi punto 2 del documento):

1. **RICHIESTA-RIPETITORI** (dal mittente): "chi può aiutarmi a portare l'oggetto X al destinatario Y?" Contiene l'identificativo globale dell'oggetto, il destinatario, la dimensione.
2. **OFFERTA** (da ogni candidato): nominativo, **posizione** (GPS o locatore: regola fissa), **gradino massimo** a cui sente il mittente con almeno 6 dB di margine, **gradino massimo** a cui è sentito dal destinatario (se noto), i due **margini in dB**, i **codici supportati** (maschera di bit: ritrasmissione selettiva, fontana, versioni), la memoria libera. **Quando risponde (deciso il 26/11/2026):** slot ricavato dal nominativo fra 8, più ascolto: chi sente un altro già in onda aspetta il primo slot libero; al tentativo successivo l'slot si sorteggia di nuovo.
3. **GRUPPO** (dal mittente): l'**elenco ordinato** dei membri ammessi e degli **esclusi** (che restano in riserva), il **gradino comune**, il **codice scelto** (il migliore supportato da tutti i membri, altrimenti la ritrasmissione selettiva), i **parametri del codice** (numero di simboli sorgente, dimensione del simbolo, seme), l'**assegnazione dei turni** e l'ora di inizio. **Turni (deciso il 26/11/2026):** guardia = 5σ dell'orologio del peggiore dei membri, turno almeno 10 volte la guardia.
4. **CONFERMA o VETO** (dal destinatario): "ti sento a quel gradino" oppure "non sento il membro X a quel gradino". Il destinatario misura davvero i ripetitori che sente, e il suo veto vale.

Chi non è nell'elenco **tace** per quell'oggetto: la priorità è delle stazioni che si ascoltano meglio.

### Regola di selezione (proposta)
1. Ordina i candidati per **gradino massimo** verso il destinatario (il più veloce prima), usando come qualità di una stazione il peggiore fra i due margini (verso il mittente e verso il destinatario).
2. Scegli il **gruppo più piccolo di almeno N_min stazioni** (di base 2, per avere ridondanza) il cui **gradino comune non è più lento di una tolleranza T gradini** rispetto al migliore (di base 1).
3. Gli altri sono **esclusi** e restano in **riserva**: entrano se un membro cade.
4. **Isteresi:** un membro escluso rientra solo se il suo margine supera di almeno 3 dB la soglia per due finestre di fila.

I due parametri **N_min** e **T** vanno tarati sul simulatore e poi sul campo. **Prima taratura sul [simulatore mesh](simulatore-mesh.md) (23/11/2026):** usare tutti i candidati è la scelta peggiore (circa 64 minuti contro 4 a 25 km); N_min = 2 con T = 1 alza la probabilità di completare da 85 % a 91-93 % con un costo di tempo contenuto; una tolleranza grande (T = 4) è un errore (34 minuti). Modello stimato, non misure.

### Informazione nel pacchetto
- Nell'OFFERTA: **classe di qualità** = gradino massimo con 6 dB di margine (4 bit) e i **margini in dB** verso mittente e destinatario (1 byte ciascuno).
- Nel GRUPPO: per ogni nominativo un campo **AMMESSO / ESCLUSO / RISERVA** e il turno assegnato.
- Nello **STATUS** del destinatario (in broadcast): una **classifica** per stazione di quanti simboli utili sono arrivati, così il mittente può togliere o riammettere un membro durante il trasferimento.

### I simboli a fontana e i turni
- Ogni simbolo ha un identificativo **ESI** che, con il seme comune, definisce da quali pezzi è composto. Per non sovrapporsi, ogni stazione usa gli identificativi **ESI = contatore × M + posizione nel gruppo** (M = numero di membri): nessuna coordinazione sui contenuti.
- Il **quando** si coordina con i turni: assegnati nel GRUPPO e legati all'**orologio** (basta un'ora esatta entro 1 secondo, già deciso).

### Cose da decidere
1. Valori di **N_min** e **T**.
2. **Chi coordina**: il mittente (come proposto, ha il contenuto), oppure il destinatario (misura meglio le stazioni che sente).
3. Quali **famiglie di codici** supportare nella prima versione (di partenza: ritrasmissione selettiva e un solo codice a fontana).
4. Se i membri **si sentono fra loro**: se no, i turni devono bastare da soli per non collidere.

## 8b2. Terminali nascosti
Due stazioni che non si sentono fra loro ma sono sentite dallo stesso ricevitore si sovrappongono anche se ciascuna ascolta prima di parlare. Per questo il protocollo non si affida all'ascolto: **turni dall'orologio** assegnati nel GRUPPO, **VETO** del destinatario, **slot** per beacon e risposte. Spiegazione completa, risultati del simulatore ed esercizi: [terminali-nascosti.md](terminali-nascosti.md).

## 8c. Formato dei frame del mesh (23/11/2026)
Codificati e decodificati in [`tools/frame_mesh.py`](../tools/frame_mesh.py), provati in `tests/sim/test_frame_mesh.py` (andata e ritorno, frame troncati scartati). **Non provati su schede.** Tutti i numeri sono big endian, il byte 0 è `0x30 | tipo`.

**Campi comuni**
- **Nominativo compatto:** 6 byte = 8 caratteri da 6 bit (cifre, lettere, `/` e `-`). Un nominativo di 8 caratteri o meno entra sempre.
- **Posizione (7 byte):** byte 0 = 0 e **locatore** a 6 caratteri (per esempio `JN53ab`), oppure byte 0 = 1 e **latitudine e longitudine a 24 bit** (risoluzione circa 1,2 m e 2,4 m): è la regola fissa, locatore **o** GPS assoluta.
- **Identificativo globale dell'oggetto (2 byte):** CRC16 del nominativo di origine più un contatore: lo stesso per mittente, ripetitori e destinatario.
- **Salti e ripetuto:** nel flag del DATA (punto 4 di [protocollo-immagini.md](protocollo-immagini.md)).

| Frame | Tipo | Byte | Contenuto |
|---|---|---|---|
| BEACON | 13 | **7** | solo il nominativo compatto |
| POLL | 14/1 | 14 | chi chiama (6), chi è interrogato (6) |
| POLL-REPLY (livello 2) | 14/2 | 22 | nominativo (6), **posizione (7)**, **RSSI e SNR** del POLL (2), maschera dei gradini (2), codici (1), memoria (2) |
| RICHIESTA-RIPETITORI | 14/3 | **21** | id oggetto **a 32 bit (4)**, nominativo di origine (6), destinatario (6), dimensione (3) |
| OFFERTA | 14/4 | **24** | id oggetto (2), nominativo (6), **posizione (7)**, gradino massimo verso mittente e verso destinatario (**un byte ciascuno**, 255 = non sentito), **i due margini in dB** (2), codici supportati (1), memoria (2) |
| GRUPPO | 14/5 | **19** + 7 per membro | id oggetto (2), codice (1: **1 selettiva coordinata**, 2 fontana), gradino comune (1), simboli sorgente K (2), dimensione del simbolo (1), seme (2), **ora di inizio UTC** (4), numero di membri (1), **modalità (1: 0 due fasi, 1 ping-pong), guardia in unità di 10 ms (1), revisione (1)** [30/11/2026]; per ogni membro nominativo (6) e **stato** (ammesso, escluso, riserva) con **turno** (1) |
| HAVE | 14/10 | **18** | [deciso il 1/12/2026] id oggetto (2), **revisione del GRUPPO** seguita (1), **base** (2) = primo blocco di sua competenza che manca, **mappa** (8) = 64 blocchi da base (1 = tenuto), RSSI e SNR con cui ha sentito il mittente (2), perdita % della finestra (1); un ripetitore la manda al mittente **nel proprio slot** (posizione nell'elenco del GRUPPO) dopo ogni finestra |
| GRAFO | 14/11 | **4 + 3n** | [deciso il 1/12/2026] dopo il giro di ascolto ogni membro dice al mittente chi ha sentito: id oggetto (2), revisione (1), numero di voci (1) e per ogni voce **posizione** (1: 0-63 ripetitore, **254 mittente, 255 destinatario**), RSSI (1), **SNR (1)** del BEACON di quella stazione a R10; il grafo usa l'SNR (l'RSSI a 8 bit si ferma a -128 dBm) |
| CONFERMA | 14/6 | 6 | id oggetto (2), esito 0 (1), gradino (1) |
| VETO | 14/6 | 12 | come CONFERMA con esito 1 e il nominativo del membro che il destinatario non sente al gradino scelto |
| VOTO | 14/7 | 12 | isofrequenza: nominativo della mobile (6), sessione (2), margine in dB (1), identificativo del nodo (1); sul canale di servizio fra i nodi ([voting-isofrequenza.md](voting-isofrequenza.md)) |
| BAND-SET | 14/64 | 14 | cambio di banda: sessione (2), profilo (1), canale (1), gradino (1), k (1), ripetizioni (1), quando (1), ora UTC (4) |
| REFL_ANNUNCIO | 14/80 | 3 + 8 a voce | **solo su Internet** (gateway → reflector V3): le stazioni sentite nella zona radio, nominativo e età |
| REFL_INOLTRO | 14/81 | 15 + frame | **solo su Internet**: busta con destinazione, origine, ttl e il frame V3 |
| REFL_ESITO | 14/82 | 9 | **solo su Internet**: consegnato, non trovato, rifiutato. Vedi [reflector-v3.md](reflector-v3.md) |
| FORZA_IMG | 14/9 | 11 | una mobile V3 **o un altro nodo** chiede a un nodo di trasmettere un'immagine (accettato se `forza_v3_da` lo consente e non c'è un QSO v2 in corso): nominativo (6), origine (1), richiesta (2) |
| SYSOP_RISP | 14/71 | 26 | risposta firmata a un comando SYSOP (codice\|0x80, esito, contatore, 4 byte di dati; 02/12/2026) |
| SYSOP_TESTO | 14/72 | 22-171 | testo da remoto firmato (slot 0-5, contatore, testo; 02/12/2026) |
| TESTO | 14/12 | 19-167 | testo breve del mobile: nominativo, posizione, identificativo, testo; due copie, senza sessione né orologio (02/12/2026) |
| SYSOP | 14/70 | 23 | comando del sysop via radio, **firmato** (HMAC-SHA256 a 8 byte, contatore): nominativo (6), comando (1: blocca in v2, sblocca, attesa a fine QSO, consenti il comando forzato da mobile e/o nodo), argomento (2), contatore (4), firma (8) |
| NODO | 14/8 | 14 | identificazione di un nodo fisso: nominativo (6), identificativo (1), canale di servizio in kHz (4), capacità (1: bit 0 voto a 2 m, bit 1 voto a 70 cm, bit 2 collegamento a 2,4 GHz, bit 3 gateway v2, bit 4 gateway V3; vedi [configurazione-nodo.md](configurazione-nodo.md)) |
| BAND-SET-FREQ | 14/67 | 17 | come BAND-SET con la frequenza in kHz (4 byte) al posto dell'indice del canale |
| BAND-ACK-FREQ | 14/68 | 10 | sessione (2), profilo (1), frequenza in kHz (4), RSSI del canale misurato (1, −128 = non misurato): conferma o controproposta |
| BAND-ACK | 14/65 | 6 | sessione (2), profilo (1), canale (1) |
| BAND-BACK | 14/66 | 5 | ritorno alla banda base: sessione (2), motivo (1) |

Lunghezze reali: BEACON 7, POLL 14, POLL-REPLY 22, RICHIESTA 21, OFFERTA 24, GRUPPO a due membri **33**, VOTO 12, BAND-SET 14. **Revisione 0.2** (opzioni TLV, profili fisici, identificativo a 32 bit) e cambio di banda: [protocollo-immagini.md](protocollo-immagini.md), punti 4 e 7b. A R14 ogni byte costa molto tempo in aria: per questo il beacon è di soli 7 byte e i frame con la posizione compaiono dal livello 2 in poi (dopo il primo contatto).

## 9. Cosa cambia nel protocollo immagini già scritto
| Punto | Oggi | Con il mesh |
|---|---|---|
| Identificativo di sessione | 16 bit casuali, due stazioni | identificativo di oggetto globale (CRC16 di origine + contatore) e salti nel flag del DATA — **fatto in `tools/frame_mesh.py` (punto 8c), provato sul PC** |
| HELLO / OFFER | nominativo, capacità | + **posizione** (locatore o GPS) e rapporto di segnale (regola fissa) — **fatto nel codec del simulatore (flag 16), provato sul PC** |
| STATUS | risposta al mittente | anche in broadcast, con soppressione dei duplicati |
| Rendezvous | R10 fisso | gradino di ascolto da decidere (punto 4) |
| Flag dei frame | LAST, RETX... | + RELAYED (flag 16, solo per i frame V3; non è il bit `RELAYED` della v2) e salti (bit 5-7) — **fatto** |

## 10. Registro delle decisioni
| Data | Decisione | Fonte |
|---|---|---|
| 11/12/2026 | **Voce diretta: ricerca automatica a R10:** appena in Voce diretta la mobile si annuncia («CQ diretto», VOCE_SESS tipo 5) a slot dall'orologio (ciclo 10 s, 4 slot da 2 s dal nominativo e gli ultimi 2 s riservati ai nodi; senza ora a tempo con CAD e ritardo casuale) e ascolta gli altri; elenco delle stazioni trovate sul display (Menu: Chiama / Prossima) e nella pagina del telefono; **il collegamento parte solo dopo la scelta dell'operatore**. Solo PC. | [voce-standard-v3.md](voce-standard-v3.md) §18 |
| 8/12/2026 | **La voce V2 è abbandonata nel firmware V3** (decisione dell'autore, per snellire il firmware e liberare RAM). **Mobile con tre modi:** **Voce standard** (V3 bloccata a Codec2 3200 su R5, nessuna negoziazione, turni a PTT, frame VOCE 14/13, bit 5 del flag = RELAYED, START ogni 10 pacchetti, turno massimo 30 s), **Voce diretta** (Codec2 da 3200 a 700C) e **Dati**; fra le due voci si passa a caldo, senza riavvio; da e verso i Dati con il riavvio. **La voce standard è la sessione della voce diretta bloccata** (non un secondo codice). **Nodo:** ripetitore della voce standard (un ripetitore per turno, elezione per ritardo di qualità, identificazione ogni 10 minuti e a fine conversazione, memoria del vincitore 5 minuti con isteresi 3 dB); **due nodi che si ascoltano vanno su frequenze diverse** (controllo automatico con avviso); ISO frequenza solo fra nodi distanti; testi del nodo come TESTO 14/12; ponte via reflector da definire. | autore, [voce-standard-v3.md](voce-standard-v3.md) |
| 3/12/2026 | **Voce diretta fra due mobili V3 (non verso nodi e ripetitori, che restano V2):** avvio per accordo a voce con voce di menu «Lunga portata»; modi 3200 a R5, 1200 a R7, 700C a R8 con pacchetti da 0,5 s; rapporto (RSSI, SNR, perdita, modo proposto) nel primo pacchetto di ogni over; stessa frequenza della V2 con altri parametri; ogni mobile sceglie il proprio modo; partenza dal modo delle PROBE (3 PROBE, circa 13 s); ritorno alla V2 solo a comando. Solo idea e simulazione della portata. | autore, [voce-diretta-portata.md](voce-diretta-portata.md) |
| 3/12/2026 | **Voce diretta: modo S, alta qualità, 2,4 GHz:** voce di menu «Voce diretta» con sottoscelta (**S (V2)** = 3200 a R5 senza negoziazione, **Lunga portata**, **Alta qualità**); risorse in più qualità: **G.711 a 64 kbit/s** a R1 (68 %) e R0 (45 %), frame da 224 byte ogni 28 ms, modi 3 e 4 del frame VOCE, portata circa 5 volte minore; gruppo: decide la stazione più debole; **2,4 GHz nella scala ma spento fino alle misure**. Solo PC. | [voce-diretta-portata.md](voce-diretta-portata.md) §10 |
| 3/12/2026 | **Snellimento:** tolti il Wi-Fi e la pagina per iPhone (solo Android, Bluetooth); **Sysop nell'app** (chiave a 32 caratteri generata dal telefono, comandi V2 1-7 firmati e risposte verificate nel telefono, la scheda trasmette il pacchetto tale e quale); **testi predeterminati nell'app**; funzioni uguali su tutto l'hardware. | [snellimento-firmware.md](snellimento-firmware.md) |
| 3/12/2026 | **Dalla voce ai dati con una richiesta in voce:** prima di un invio a un nominativo il mittente manda un **testo V2** sul canale della voce Standard («V3 mittente>destinatario IMG 38KB»); il destinatario risponde **SI con il PTT o NO con il volume** (testo V2 di risposta); solo con il SI si passa ai dati V3, con NO o 20 s senza risposta l'invio non parte; **CQ:** avviso e dopo 20 s si passa ai dati, senza dialogo. La V2 non cambia. | [voce-v2-nel-v3.md](voce-v2-nel-v3.md) §3c |
| 3/12/2026 | **Voce diretta con tre sottomenu:** **Diretta standard** (la V2 tal quale su frequenza comune: per tutti i partecipanti di un QSO a breve o brevissima distanza, n utenti; l'unico modo sicuro provato sul campo), **Alte prestazioni** (punto-punto o lunga distanza) e **Alta qualità** (G.711 in FSK a cortissima distanza, 20-30 m, nodi casalinghi); altri modi in futuro dentro lo stesso menu; il 2,4 GHz resta nella scala ma non nel menu; nodi in altura probabilmente LoRa, nodi casalinghi probabilmente FSK: da decidere con le prove; poi il reflector per la compatibilità piena con il V3. | [voce-v2-nel-v3.md](voce-v2-nel-v3.md) §3b |
| 3/12/2026 | **Menu della voce nel firmware con voce V2:** la voce V2 (Standard, 3200) è l'**unica modalità della v2 rimasta, immutata**; **Range** sostituito dalla **Voce diretta** (sottomenu Lunga portata e Alta qualità), anche la **Diretta della v2**; il **Messaggio della v2** sostituito dal messaggio vocale V3 con le regole delle immagini; **nessun riavvio** per cambiare modo (R14-R0 e 2,4 GHz). Punto fermo: compatibilità con le infrastrutture V2. **Studio futuro:** G.711 per nodi casalinghi a cortissima distanza e reflector con transcodifica Codec2 ↔ G.711. | [voce-v2-nel-v3.md](voce-v2-nel-v3.md) |
| 2/12/2026 | **Messaggi sul V3:** messaggio vocale (oggetto tipo 3, Codec2 3200, pezzi da 16 byte con 2 frame, intestazione nel pezzo 0, fino a 163,8 s, ascolto fino al primo pezzo mancante) e testo libero (tipo 2) come oggetti; la **voce in tempo reale resta V2 a 3200**; un solo nodo V2+V3. | autore, [messaggi-v3.md](messaggi-v3.md) |
| 2/12/2026 | **Testi predeterminati senza GPS, NTP o telefono:** cinque testi a campo libero (come TEXT1-5 della V2, impostabili dalle pagine), frame TESTO 14/12 con nominativo e **posizione sempre presente** (locatore fisso se mancano telefono e GPS), identificativo, due copie a un secondo, CAD; i messaggi SYSOP della V2 restano invariati. | autore, [invio-senza-gps-ntp.md](invio-senza-gps-ntp.md) |
| 2/12/2026 | **Ora dai beacon:** BEACON da 7 a 16 byte (UTC ms, incertezza, salti); vince l'incertezza minore; chi riceve aggiunge durata in aria e 10 ms per salto; massimo 4 salti; non si trasmette l'ora con incertezza sopra 1000 ms; senza ora le funzioni a turni restano disattivate. | autore, [coordinamento-orario.md](coordinamento-orario.md) |
| 2/12/2026 | **SYSOP V3:** il frame 14/70 accetta gli stessi codici 1-7 della V2 (stessi parametri ed esiti) e i comandi V3 rinumerati da 16 (blocca/sblocca, attesa, forzato) più stato esteso, frequenza V3, gradino; risposta 14/71 firmata; testi da remoto 14/72; i comandi V2 in modo 5 restano. | autore, [messaggi-v3.md](messaggi-v3.md) |
| 2/12/2026 | **Ping-pong a orologio:** turno dei ripetitori a rotazione fissa dall'orologio (slot/2 fra i vivi dell'altro gruppo), STATUS di D dopo il frame di fine finestra, D impara numero di ripetitori, guardia e gradino dall'**opzione 9** dell'OFFER; ogni ripetitore apre la sessione con D nel proprio turno; `start_utc` = fine stimata dell'apertura; i blocchi già mandati si azzerano solo dopo una risposta sentita. | autore, [allineamento-mesh.md](allineamento-mesh.md) |
| 1/12/2026 | **Grafo di ascolto ([allineamento-mesh.md](allineamento-mesh.md), punto 11):** giro di ascolto a slot dopo il GRUPPO provvisorio (un BEACON per membro, poi una GRAFO a testa e quella del destinatario); due ripetitori **si coprono** se l'incrocio supera il margine del mittente meno 6 dB; la modalita' cambia **dalle HAVE** (due finestre con perdita > 20 % sul ping-pong -> due fasi, GRUPPO con revisione + 1; si torna al ping-pong solo con 3 dB di isteresi). | autore |
| 1/12/2026 | **Frame HAVE:** sottotipo mesh **14/10, 18 byte** (id oggetto, revisione, base di competenza, mappa a 64 blocchi, RSSI, SNR, perdita); **slot di risposta dalla posizione nell'elenco del GRUPPO** (ammessi, poi riserva). L'unità dei pezzi assegnati ai gruppi è il **blocco** (frame DATA). | autore |
| 30/11/2026 | **Ping-pong nel GRUPPO ([allineamento-mesh.md](allineamento-mesh.md), punto 7):** il mittente sceglie **ping-pong se almeno 3 ripetitori che non si coprono, altrimenti due fasi**; un ripetitore è **caduto dopo 2 finestre senza HAVE** e il GRUPPO riassegna i pezzi; **un frame per slot** con guardia 5σ. Studio: con 2 ripetitori la caduta annulla il vantaggio, con 3-4 resta circa -20 %. | autore |
| 30/11/2026 | **Allineamento del Mesh agli studi su punto-punto, CQ e linea ([allineamento-mesh.md](allineamento-mesh.md)):** (1) **sovrapposizione anche a 2 salti** (rilancio nel proprio turno appena arriva il pezzo) al posto delle due fasi; (2) **ritrasmissione selettiva coordinata dal GRUPPO nel punto-punto, fontana nel CQ** (sostituisce "fontana nei gruppi" del 25/11); (3) **riserva attiva** come terzo ruolo nel GRUPPO (ascolta e tiene i pezzi, entra se un membro cade, non rallenta il nucleo); (4) soglie di margine: **6 dB per le catene di ripetitori, 3 dB per i ricevitori CQ**. Da simulare: due ripetitori in parallelo a 2 salti. | autore |
| 26/11/2026 | **Immagini via ripetitori e reflector: sì.** Formato dell'immagine: **JPEG progressivo** preparato sul telefono o sul PC. | autore |
| 26/11/2026 | **Telefono:** pagina web (Web Bluetooth) per prima, applicazione nativa per l'iPhone in seguito. **Negozio nei nodi:** un nodo o ripetitore con microSD può tenere gli oggetti per un mobile non collegato. | autore, [ble-telefono.md](ble-telefono.md) |
| 26/11/2026 | **BOOST oltre l'1% di ciclo: solo avviso**, il nodo non scende da solo. | autore, [boost.md](boost.md) |
| 26/11/2026 | **Reflector V3:** niente stanze (canale 0 come la v2); limite di velocità per client e **tetto di 64 kB per oggetto**, come la radio. **Chiave SYSOP:** si cambia solo da seriale o web, mai via radio. | autore, [reflector-v3.md](reflector-v3.md) |
| 26/11/2026 | **Telefono ↔ scheda via BLE** (non Bluetooth classico) per testo, file piccoli e immagini; **il buffer è il telefono** (la microSD è solo di nodi e ripetitori: la radio occupa tutti i pin); la scheda chiede i blocchi a richiesta e tiene 3 kB. | autore, [ble-telefono.md](ble-telefono.md) |
| 26/11/2026 | **Modalità BOOST +20 dBm**: estrema, per ogni profilo, di base spenta (potenza normale +17 dBm), si attiva solo con conferma del rischio tecnico. | autore, [boost.md](boost.md) |
| 26/11/2026 | **Gradini e chip** (dal confronto con i datasheet): R3 solo fra chip della stessa famiglia; R0 solo SX1278; R12-R14 solo con TCXO annunciato; FSK a 64 byte sull'SX1278; +17 dBm in continuo sull'SX1278. | autore, [confronto-datasheet.md](confronto-datasheet.md) punto 6 |
| 23/11/2026 | Il beacon contiene il **solo nominativo**. Poi, fra stazioni che si sono ascoltate, si scambiano nominativo, rapporto e posizione. | autore |
| 23/11/2026 | **Nominativo, rapporto di segnale e posizione (locatore o GPS)** sono elementi fissi di ogni collegamento. Nessuna privacy. | autore, [regole-radioamatoriali.md](regole-radioamatoriali.md) |
| 23/11/2026 | Il primo contatto può essere il solo nominativo. | autore |
| 23/11/2026 | Più ripetitori contemporanei, ricezione da più stazioni con identificazione dei pacchetti mancanti. | autore |
| 23/11/2026 | I ripetitori a fontana devono comunicarsi **un protocollo comune**; **meno stazioni ma più veloci**: una stazione in scarsissima portata, che imporrebbe un gradino lento, è **esclusa**; il pacchetto contiene l'informazione per decidere. (Punto 8b.) | autore |
| 23/11/2026 | **Densità attesa: circa 5 stazioni per zona.** | autore |
| 23/11/2026 | **Il gruppo di ripetitori è coordinato dal mittente** (il destinatario può mettere il veto). | autore |
| 23/11/2026 | Regola "pochi e veloci" di partenza: **almeno 2 membri, tolleranza di 1 gradino** (da tarare sul simulatore). | autore |
| 23/11/2026 | Primo passo del piano: **simulatore mesh sul PC**. | autore |
| 26/11/2026 | **Progetto del reflector V3** ([reflector-v3.md](reflector-v3.md)): sostituto compatibile del reflector v2 (stesso collegamento, stesso file dei client, stesso comportamento per voce e testo); estensione V3 dichiarata nei HELLO e KEEPALIVE, rubrica delle stazioni sentite e inoltro di buste V3; riferimento in Python provato contro il vero `vlnode` della v2. | autore, prove |
| 26/11/2026 | **Decise (domande):** il comando forzato di immagini **non interrompe mai** un QSO v2; **una chiave SYSOP per nodo**; il **reflector V3 sostituirà il reflector v2** (deve parlare il protocollo v2 invariato ai nodi v2 e il V3 ai nodi V3: sostituzione compatibile, la v2 non cambia); la configurazione si fa con una **pagina web nella pagina di installazione** ([`site/nodo.html`](../site/nodo.html)). | autore |
| 26/11/2026 | **Ascolto della scheda singola (decise):** a riposo turni dall'orologio fra v2 e V3; con voce v2 (radio o rete) il nodo resta in v2 fino alla fine del QSO più un'attesa di 1-255 minuti; **lock** in v2 fino allo sblocco da seriale, web o comando **SYSOP via radio** (frame V3 firmato); se la configurazione lo consente una mobile V3 **o un altro nodo** può forzare l'invio di immagini. Principio: un nodo V3 si usa come un nodo v2 con le solite funzioni, ma si relaziona di più con gli altri nodi e con le mobili grazie al V3. La seconda scheda della topologia doppia è la radio del voto. Vedi [configurazione-nodo.md](configurazione-nodo.md). | autore |
| 26/11/2026 | **Configurazione del nodo scelta dal sysop:** ruolo per protocollo (v2 e V3 separatamente: **gateway** o **pappagallo**; il gateway senza Internet ripiega: v2 pappagallo, V3 mesh) e topologia (**singola**, **doppia** con la radio del voto, **tripla** con anche il 2,4 GHz). Il gateway v2 con Internet si comporta esattamente come un nodo v2. Vedi [configurazione-nodo.md](configurazione-nodo.md) e `tools/config_nodo.py`. | autore |
| 26/11/2026 | **Nodo a scheda singola, situazione di partenza (decise):** con Internet manda la voce in rete e usa l'infrastruttura v2 (nessuna ritrasmissione in RF); senza Internet fa il **pappagallo** (memorizza il messaggio vocale e lo ripete a fine trasmissione); in RF aspetta 300 ms + ritardo per qualità su 400 ms e ascolta; **solitario** (nessun altro nodo sentito in 30 minuti) non aspetta; ogni nodo manda il frame NODO. Vedi [voting-isofrequenza.md](voting-isofrequenza.md) e `tools/nodo_semplice.py`. | autore |
| 26/11/2026 | **Nodo senza canale di voto (scheda singola):** analizzato in [voting-isofrequenza.md](voting-isofrequenza.md), punto 4b. Proposta: il nodo muto aspetta 300 ms e ritrasmette solo se in RF non sente partire un altro nodo (doppio accesso 0-1 % se i nodi si sentono); alternativa: voto in time-sharing a 70 cm. Da decidere. | simulatore |
| 26/11/2026 | **Decise (dalle simulazioni):** (1) le **OFFERTE** rispondono con **slot dal nominativo più ascolto**, 8 slot (chi sente uno già in onda aspetta il primo slot libero); i tentativi successivi sorteggiano di nuovo lo slot; (2) i **turni del GRUPPO** hanno **guardia = 5σ dell'orologio del peggiore dei membri** e **turno almeno 10 volte la guardia** (un turno è una raffica di frame). Vedi [simulatore-mesh.md](simulatore-mesh.md). | autore, simulatore |
| 26/11/2026 | **Due canali di servizio del voto possibili: 144,900 MHz (2 m, solo SX1278, una antenna bibanda) e 433,850 MHz (70 cm, qualunque chip, due antenne).** Due nodi votano solo sullo stesso canale; ogni nodo annuncia il proprio nel frame NODO (NODE_INFO); basta un nodo con SX1262 perché la zona usi i 70 cm. Dettagli e confronto in [voting-isofrequenza.md](voting-isofrequenza.md). | autore |
| 26/11/2026 | **Canale di servizio del voto a 144,900 MHz (banda 2 m), fisso** (sostituisce 433,850 MHz e poi 144,850 MHz, che è un canale dei gateway voce digitale; 144,900 è fra i sette canali liberi del segmento MGM): evita la seconda antenna per nodo; antenna collineare bibanda e duplexer 2 m / 70 cm per le due radio; modo FSK stretto, voto affidabile fino a circa 30 km. Attenzione: la terza armonica cade a 434,700 MHz (filtro passa-basso). Vedi [voting-isofrequenza.md](voting-isofrequenza.md). | autore |
| 26/11/2026 | **Decisioni sui punti aperti:** indici 3-15 del profilo 0 **riservati**, solo frequenza esplicita; scansione RSSI **a cura del ricevitore**, che propone la frequenza nel BAND-ACK-FREQ; **un solo tentativo** per il VOTO (doppio accesso residuo circa 3 %); radio di servizio del nodo = **scheda di trasmissione** del nodo (da verificare sul ripetitore a due schede). | autore |
| 26/11/2026 | **Frequenze configurabili:** nel firmware ogni frequenza dei canali di T3 e T-Beam è liberamente configurabile (si controlla solo il campo del chip); le frequenze a 2,4 GHz del modulo sono configurabili a piacere dentro la banda radioamatoriale 2400-2450 MHz, sulla griglia del modulo. Le tabelle sono valori di partenza; il cambio di canale può portare la frequenza esplicita (BAND-SET-FREQ). Nota in [regole-radioamatoriali.md](regole-radioamatoriali.md). | autore |
| 26/11/2026 | **Canali del profilo 0 (band plan ARI):** incontro a **433,475 MHz** (cambiato il 03/12/2026: prima 433,700), servizio del voto a **433,850 MHz** (entrambi 125 kHz), canale stretto a 433,955 MHz (62,5 kHz); tabella in [band-plan.md](band-plan.md), punto 3, e `tools/canali.py`. | autore |
| 25/11/2026 | **Decisioni di partenza** (dalla lista delle aperte): ruolo "nodo mesh" a sé; ritrasmissione selettiva e fontana nei gruppi; **canale di servizio del voto = frequenza dedicata** nella banda 430-440 MHz, uno per zona (poi fissato a 433,850 MHz), modo veloce nei 125 kHz e antenne in alto; **canale delle immagini negoziato nell'HELLO**; gradino di ascolto **R10 fisso**; beacon fisso a 10 minuti con slot; ripetitori per rapporto di segnale, massimo 2 salti; canale a 2,4 GHz scelto con **scansione RSSI dei due lati**; soglia del cambio di banda **25 dB** (da tarare); **firma di autenticità**: opzione prevista e non attiva; identificazione ogni **10 minuti** nei trasferimenti lunghi. | autore |
| 24/11/2026 | **Revisione 0.2 dei frame:** opzioni in coda, profili fisici e **cambio di banda** (per esempio 2,4 GHz) negoziabile quando il collegamento è molto forte; banda base come canale di incontro e di ripiego. Identificativo a 32 bit, gradino a un byte, sottotipi riservati. Vedi [protocollo-immagini.md](protocollo-immagini.md), punto 7b. | autore |
| 23/11/2026 | **L'infrastruttura v2 esistente non si modifica.** Il V3 è retrocompatibile **solo** per voce, messaggio vocale e testo del protocollo v2; tutto il resto (immagini, beacon, mesh, voto) è aggiunto con frame V3. Il voto è fra nodi V3; un ripetitore v2 non vota. Vedi [compatibilita-v2.md](compatibilita-v2.md). | autore |
| 23/11/2026 | **Internet non è un mezzo affidabile** in un progetto radioamatoriale: è solo un aiuto per la sperimentazione. Nessun annuncio o coordinamento fra i nodi passa da Internet: va via radio (stessa ragione per cui l'orologio è NTP **o** GPS). Il voto fra due nodi in isofrequenza avviene via radio sul canale di servizio (frame VOTO); ritardo massimo di partenza 200 ms (compensato dal loop del microfono della v2). | autore |
| 23/11/2026 | La banda di riferimento resta **430-440 MHz** (gamma del servizio di radioamatore; la divisione in fette fra i servizi non interessa allo studio, e cambia nei paesi vicini). Non è larga e non è libera da altri servizi: si lavora il più possibile in **isofrequenza**. Nella voce, due nodi che sentono insieme la mobile non devono trasmettere tutti e due; chi instrada per primo si decide con un'elezione per qualità. Il voting vero non è obbligatorio. (Vedi [voting-isofrequenza.md](voting-isofrequenza.md).) | autore |
| 23/11/2026 | I **terminali nascosti** vanno gestiti con turni dall'orologio e veto del destinatario, non con il solo ascolto: simulato nei beacon e nel gruppo di ripetitori. Spiegazione in [terminali-nascosti.md](terminali-nascosti.md). | autore, simulatore |
| 23/11/2026 | Va studiata una **tecnologia di voting** per la modalità VOCE (probabilmente VoLoRa v2): due nodi a copertura **parzialmente** sovrapposta; una sovrapposizione ampia e stabile sulla stessa frequenza non è possibile (lo gestiscono i radioamatori). Logica proposta: [voting-isofrequenza.md](voting-isofrequenza.md). (Punto 10b.) | autore |
| 22/11/2026 | La precisione dell'orologio richiesta è bassa: NTP o GPS bastano (anche per gli slot). | autore, [applicazione.md](applicazione.md) |

## 10b. Voting nella modalità VOCE (da studiare)
Requisito dell'autore (23/11/2026): quando le stazioni usano la modalità **VOCE** (da individuare, probabilmente quella del **VoLoRa v2**), il protocollo V3 dovrà prevedere una **tecnologia di voting**.

- **Perché.** La larghezza di banda di LoRa è grande: è più corretto **non occupare più frequenze per lo stesso servizio**. Più nodi dello stesso servizio possono avere una **copertura parzialmente sovrapposta**, e la periferica deve poter **scegliere** quale usare.
- **Cosa deve poter fare la periferica radio in modalità normale:** collegarsi al nodo migliore fra **due nodi a copertura parzialmente sovrapposta** e cambiare quando le condizioni cambiano, con isteresi per non rimbalzare. **Con la regola di compatibilità v2** ([compatibilita-v2.md](compatibilita-v2.md)) la periferica v2 non cambia: la scelta è **lato nodo** (elezione per qualità, memoria del vincitore, voto via radio); la periferica sceglie davvero solo se i nodi hanno frequenze diverse.
- **Vincolo noto (regola dei radioamatori):** **due nodi con copertura radio ampiamente e stabilmente sovrapposta sulla stessa frequenza non sono possibili**: si disturberebbero. Una sovrapposizione **limitata** (una zona dove la mobile passa) invece è il caso voluto: vedi l'aggiornamento qui sotto. La gestione è affidata ai radioamatori che installano i nodi, come si fa con i ripetitori. Il protocollo non deve cercare di risolvere la sovrapposizione sulla stessa frequenza, ma deve rendere possibile la scelta quando le frequenze (o i turni) sono diversi.
- **Ancora da studiare:** la frequenza del canale di servizio fra i nodi, quante ripetizioni del VOTO, il cambio **durante** un turno di parola (di base no), il nominativo perso se manca il pacchetto START della v2, e il comportamento con un nodo che si ascolta male. La metrica (margine in dB), l'isteresi (3 dB) e il ritardo (200 ms) sono nella proposta.
- **Aggiornamento del 23/11/2026 (secondo requisito dell'autore).** La banda di riferimento è **430-440 MHz** (la gamma del servizio di radioamatore; la divisione in fette fra i servizi non interessa allo studio). È condivisa con altri servizi e non larga: i canali larghi non si possono moltiplicare, quindi si lavora il più possibile in **isofrequenza**. Quando la stazione mobile è quieta e comincia a trasmettere, può essere ricevuta da **due nodi insieme**: **non devono trasmettere tutti e due** (doppio accesso), la stazione deve poter sapere a quale nodo si collega e i nodi devono sapere **chi dei due instrada per primo**. Il voting vero non è obbligatorio; basta questo. Logica proposta (elezione per qualità con ritardo, annuncio fra nodi, memoria del vincitore con isteresi), simulatore e risultati: [voting-isofrequenza.md](voting-isofrequenza.md).
- **Stato:** logica proposta e simulata sul PC (due nodi, una mobile). Non provata su schede.

## 11. Da decidere
1. ~~**Quante stazioni** per zona~~ **Deciso: circa 5.** Con 5 stazioni il beacon a R14 collide poco: nel [simulatore mesh](simulatore-mesh.md) il beacon senza coordinamento arriva nell'80 % dei casi e con slot adattivo nel 100 %.
2. ~~**Gradino di ascolto**~~ **Deciso il 25/11/2026: R10 fisso** (125 kHz SF12, beacon da circa 1 s). R12 e R14 si rivalutano dopo le misure dei gradini stretti fra schede vere.
3. **Anti collisione:** ~~CAD più ritardo casuale~~ Il solo ascolto non basta (terminali nascosti, [terminali-nascosti.md](terminali-nascosti.md)): **slot dall'orologio**, con ascolto come aiuto. Da confermare con le prove.
4. ~~**Intervallo del beacon**~~ **Deciso il 25/11/2026: fisso, 10 minuti, con slot** dal nominativo e dall'orologio.
5. ~~**Ripetizione:**~~ **Deciso il 25/11/2026: per rapporto di segnale** (margine migliore verso mittente e destinatario), **massimo 2 salti**.
6. ~~**Codici a fontana** oppure ritrasmissione selettiva~~ **Deciso il 25/11/2026: ritrasmissione selettiva sul collegamento diretto, codice a fontana nei gruppi di ripetitori; modificato il 30/11/2026: selettiva coordinata nel punto-punto anche nei gruppi, fontana solo nel CQ.** Il codice a fontana è in `tools/fontana.py` (circa 1,6 simboli in più per generazione di 128 pezzi); il costo di calcolo sull'ESP32 va misurato.
7. ~~**Ruolo del firmware**~~ **Deciso il 25/11/2026: "nodo mesh" è un ruolo a sé** (beacon, polling, ripetizione e invio insieme); voce/testo e immagini restano ruoli separati.
8. **Convivenza con la voce v2** sullo stesso canale: **canale proprio per il V3** (e CAD), vedi [compatibilita-v2.md](compatibilita-v2.md); la coesistenza con le stazioni v2 va misurata sul campo.

## 12. Piano
1. **Misura** in laboratorio dei gradini lenti (R11-R14) fra le due T3: fin dove si sentono senza correzione di frequenza. *Strumenti pronti nell'app (F10, serie programmata), guida in [prova-gradini-lenti.md](prova-gradini-lenti.md); **misure ancora da fare**.*
2. **Simulatore mesh** (sul PC): *fatto* — beacon con terminali nascosti, gruppo di ripetitori, fontana vera, voto fra due nodi ([simulatore-mesh.md](simulatore-mesh.md), [voting-isofrequenza.md](voting-isofrequenza.md)). Restano le risposte OFFERTA con terminali nascosti e l'errore dell'orologio nei turni.
3. **Frame**: *fatto sul PC* (punto 8c, `tools/frame_mesh.py`): posizione, rapporto, identificativo globale, salti, BEACON, POLL, POLL-REPLY, RICHIESTA, OFFERTA, GRUPPO, CONFERMA/VETO, VOTO. Non provati su schede.
4. **Firmware di prova** del beacon e del polling su due-tre schede.
