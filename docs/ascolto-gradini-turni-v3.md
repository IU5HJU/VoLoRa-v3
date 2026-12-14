# Turni di ascolto, gradini R5 e R10 e la logica del collegamento (stato al 14/12/2026)

Questo documento spiega **chi ascolta dove e quando**, perché esistono R5 e R10, come una stazione **cerca** l'altra quando si perde, come il **nodo** divide la sua radio fra voce e dati e come una **mobile** cambia modo. Completa [scala-modi.md](scala-modi.md) (numeri dei gradini), [protocollo-immagini.md](protocollo-immagini.md) (frame e negoziazione), [voce-standard-v3.md](voce-standard-v3.md) (la voce) e [invii-v3-quadro.md](invii-v3-quadro.md) (gli invii). I numeri delle tabelle sono **calcolati con il codice vero** (`estimate.h`, `img_proto.h`); le descrizioni del comportamento vengono dal codice e dai log delle schede (13-14/12/2026); dove una cosa è una conseguenza che **non ho visto in un log** lo scrivo.

## 1. Il vincolo di partenza
Ogni scheda ha **una radio sola**: in ogni istante è su **un solo gradino** (modulazione, banda, fattore di spreading) e **o trasmette o ascolta**. Due schede si sentono **solo se sono sullo stesso gradino e sulla stessa frequenza nello stesso momento**. Tutta la complessità qui sotto nasce da questo: bisogna **darsi appuntamento**, **restare d'accordo** mentre si cambia gradino e **ritrovarsi** se ci si perde.

## 2. I gradini (R0-R14), con i numeri del codice
Frequenza liberamente configurabile; sensibilità dalle formule Semtech (stima dello studio, **non misure**); «25 B» è la durata in aria di un frame di 25 byte (un HELLO senza opzioni); «dati» è la dimensione del pezzo e la velocità netta con l'SX1278.

| Gradino | Modulazione | In aria 25 B | Sensibilità | Dati (pezzo, velocità netta) | Fallback* | Uso |
|---|---|---|---|---|---|---|
| **R0** | FSK 150 kbit/s | 2 ms | −102 dBm | 48 B, 114 kbit/s | 30 s | dati, vicini e forti (**solo SX1278**) |
| R1 | FSK 100 kbit/s | 3 ms | −103 | 48 B, 76 kbit/s | 30 s | dati |
| R2 | FSK 50 kbit/s | 5 ms | −106 | 48 B, 38 kbit/s | 30 s | dati |
| R3 | LoRa BW500 SF6 | 9 ms | −116 | 240 B, 34 kbit/s | 30 s | dati (non su tutti i chip) |
| R4 | LoRa BW500 SF7 | 15 ms | −118,5 | 240 B, 20 kbit/s | 30 s | dati |
| **R5** | **LoRa BW250 SF7** | **31 ms** | **−121,5** | 240 B, 10 kbit/s | 30 s | **voce standard, testi V3**, dati |
| R6 | LoRa BW250 SF8 | 57 ms | −124 | 240 B, 5,7 kbit/s | 30 s | voce diretta lenta, dati |
| R7 | LoRa BW250 SF9 | 103 ms | −126,5 | 240 B, 3,2 kbit/s | 30 s | voce diretta, dati |
| R8 | LoRa BW125 SF9 | 206 ms | −129,5 | 240 B, 1,6 kbit/s | 30 s | dati |
| R9 | LoRa BW125 SF10 | 412 ms | −132 | 240 B, 0,87 kbit/s | 30 s | dati |
| **R10** | **LoRa BW125 SF12** | **1,48 s** | **−137** | 64 B, 173 bit/s | 30 s | **incontro** (HELLO), ricerca |
| R11 | LoRa BW62,5 SF12 | 2,97 s | −140 | 32 B, 65 bit/s | 47 s | ricerca a calendario, dati molto lenti |
| R12 | LoRa BW31,25 SF12 | 5,9 s | −143,1 | 32 B, 32 bit/s | 95 s | idem (**solo con TCXO**) |
| R13 | LoRa BW15,6 SF12 | 11,9 s | −146,1 | 32 B, 16 bit/s | 190 s | idem (solo TCXO) |
| R14 | LoRa BW7,8 SF12 | 23,8 s | −149,1 | 32 B, 8 bit/s | 380 s | idem (solo TCXO) |

\* **Fallback** (`fallbackS`): silenzio dopo il quale una stazione che aveva un collegamento lo considera **perso**: 12 durate di un frame di dati, **mai meno di 30 s**.
Ogni stazione annuncia nell'HELLO la **maschera dei gradini** che il suo chip e la sua frequenza permettono (R0 solo SX1278, R12-R14 solo con TCXO); si usano **solo i gradini comuni** alle due.

### 2.1 R10: il gradino di incontro
- **Perché R10:** è il più sensibile che regge ancora **quarzi normali** senza TCXO (SF12 a 125 kHz) e il suo HELLO (1,5 s) si sente ben oltre la portata dei dati veloci. **Ogni invio comincia da qui**: HELLO, risposta con **RSSI e SNR** del mittente, scelta del gradino più veloce con 6 dB di margine, MODE-SET, PROBE, e poi si cambia. Con segnali forti (−30…−60 dBm, le prove a pochi metri) si passa subito a R0-R2.
- **Chi ascolta a R10:** una mobile in **modo Dati** a riposo; il nodo quando ha aperto i **dati**; una mobile in **voce diretta** a riposo (ciclo da 10 s, sotto); chiunque stia **cercando** (calendario).
- **Costo:** un HELLO da 25 byte dura 1,5 s e una risposta con posizione di più: per questo un incontro costa **qualche secondo**, ma il primo invio andato bene dopo l'avviso aveva l'HELLO risolto in 3-4 s (log 13-14/12).
- **Misura sul PC e sulle schede:** a R10 la perdita di un frame a −124 dBm è già alta; sotto la sensibilità (−137 dBm) non c'è incontro e si passa alla ricerca a calendario (§4).

### 2.2 R5: voce standard e testi
- **Voce standard V3** (Codec2 3200 bloccato): frame da 196 byte (214 con START), **0,16 s in aria**, **33 % di occupazione**; turno massimo 30 s con PTT, CAD prima di trasmettere, parità XOR 1 ogni 4 ([voce-standard-v3.md](voce-standard-v3.md)).
- **Testi V3 (TESTO 14/12)**: gli **avvisi e le risposte SÌ/NO** viaggiano qui. Un testo da 43 byte dura **43-46 ms** in aria (misurato dalla scheda: «in aria 43 ms (massimo)»); si manda in **due copie a 1 s** una dall'altra (`kTextRepeatGapS`) perché una sola potrebbe perdersi.
- **Chi ascolta a R5:** una mobile in **Voce standard**, il **nodo** quando è in voce (di base sempre: «ascolto sempre» a R5, il ripetitore della voce), una mobile in Dati **solo** quando va a R5 per un avviso (pochi secondi).
- **R5 non è un gradino di incontro dei dati:** una mobile in Dati ascolta a **R10**, non a R5 (per questo gli avvisi vanno **due volte**, a R5 per chi è in Voce e a R10 per chi è in Dati: [invii-v3-quadro.md](invii-v3-quadro.md) §3 e §5).

## 3. Chi ascolta dove: i turni, per situazione

| Situazione | Dove ascolta | Per quanto | Note |
|---|---|---|---|
| **Mobile in Dati, appena accesa o mai collegata** | R10, **sempre** | indefinitamente | `hadLink` falso: nessun fallback, nessuna ricerca |
| **Mobile in Dati dopo una sessione** (ha sentito qualcuno) | R10 e poi il **calendario** (§4): senza TCXO R10-R11-R10-R10, 120 s a voce | dopo 30 s di silenzio inizia a ruotare | vedi la **conseguenza** in §4.3 (visto nei log) |
| **Mobile in Dati che manda** | HELLO a R10 (al gradino corrente per il primo), poi calendario solo se si perde | fino a 600 s di HELLO | §5 |
| **Mobile in Voce standard** | R5, sempre | | non sente R10 e non fa immagini |
| **Mobile in Voce diretta a riposo** | R10 in **cicli da 10 s** (i primi 8 s per annunci a slot dal nominativo, gli **ultimi 2 s riservati ai nodi**) | | il BEACON con l'ora del nodo a R10 esce in quegli ultimi 2 s ([coordinamento-orario.md](coordinamento-orario.md) §9) |
| **Nodo in modo Voce** | R5 (ripetitore della voce standard, ascolta i testi V3) | sempre, finché non serve il dato | non sente R10 |
| **Nodo in modo Dati** | R10 (poi il gradino negoziato) | finché la sessione è aperta | **sordo alla voce** |
| **Nodo con un avviso a R10** | R10 per **45 s** (+ ripetizione a 20 s) | | per chiamare una destinataria in Dati |

**Finestra dei nodi:** il BEACON del nodo a R5 ogni 10 minuti e (spunta di base accesa) uno a R10 nella **finestra riservata ai nodi** (inizio 8,1-8,4 s dal nominativo, dura 1,3 s) portano l'**ora UTC**. **Finestra dati periodica del nodo: TOLTA il 14/12/2026.** Era stata scritta la mattina (10 s a R10 ogni 60 s, BEACON con la finestra, campo nella pagina del nodo, commit `c28b9ca`) per permettere a una mobile lontana di raggiungere il nodo a R10; poi, con lo studio [hello-r10-nodo-v3.md](hello-r10-nodo-v3.md) (nodo a riposo a R10, HELLO R10 di sveglia per la voce), l'autore l'ha giudicata superflua e l'ha fatta togliere. **Resta nella mobile** l'anticipo dell'HELLO: se in attesa del prossimo tentativo sente un BEACON a 18 byte con `winIn = 0`, lo manda subito (`Station::onBeacon`, `windowHurried`; prova `helloHurry` in `tests/test_node_radio.cpp`). **Finché lo studio non è realizzato, un nodo in voce a R5 non sente chi lo chiama a R10 (solo con il SÌ in voce o per un invio suo).**

## 4. La ricerca a calendario (la parte più complessa)

### 4.1 Lo stato del collegamento (`Link`, `img_proto.h`)
Ogni stazione tiene: il **gradino corrente**, l'**ultimo istante in cui ha sentito o trasmesso qualcosa** (`lastHeard`), se **ha mai avuto un collegamento** (`hadLink`), se lo ha **perso** (`lost`) e un eventuale **blocco** (`hold`).
- Una stazione **sente un frame** → `lastHeard` aggiornato; se non è un HELLO: `lost = false`, `hold = false` (il collegamento c'è).
- **Silenzio** oltre `fallbackS(gradino)` (30 s minimo) **e** `hadLink` → **`lost = true`**, e da quel momento si ruota sul calendario.
- **Anche trasmettere rinfresca `lastHeard`** (`onTx`): per questo un mittente che manda HELLO in continuazione non va mai in «perso» da solo (visto nel log del 14/12: 86 s di HELLO a R0).
- Se da perso si sente un **HELLO**: si **blocca** la ricerca (`hold`) per `max(12 × durata di una PROBE, 60 s)` e si risponde: chi cerca resta fermo ad aspettare che il mittente finisca l'incontro.

### 4.2 Il calendario
Ordine dei gradini della ricerca, **ristretto ai gradini comuni** alle due stazioni (se non si conosce l'altra: solo R10):
**R10, R11, R10, R12, R10, R13, R10, R14** (le voci che i due chip non supportano si saltano).
- Ogni gradino resta in ascolto per `scanDwellS` = **3 × (durata di un frame da 25 B + 2 × 0,15 s), mai meno di 120 s** → **120 s** per ogni voce del calendario.
- **R12-R14 esistono solo con il TCXO**: la mobile e il nodo di queste prove (SX1278, `tcxo=0`) hanno quindi il calendario **R10, R11, R10, R10**: **ciclo di 8 minuti, R10 per 6 minuti su 8** (75 %) e **R11 per 2 minuti ogni 8**. Con il TCXO le voci sono 8 e il ciclo dura **16 minuti**, con R10 per metà del tempo.
- **R10 compare spesso**: serve perché l'incontro normale è a R10, mentre R11-R14 sono i gradini più lenti e sensibili per chi si è allontanato (la portata vera fra R10 e R14 sono circa 12 dB).
- **Il calendario parte da R10** (`elapsed = 0` all'istante della perdita, `lostSince = lastHeard + fallback`): ognuno, conoscendo l'ora della perdita, calcola da solo dove deve essere l'altro, senza scambiarsi nulla.
- Il **mittente** cerca allo stesso modo (`Resync`): HELLO a ogni voce del calendario, attese come per l'HELLO normale; rinuncia dopo `max(3 × il ciclo, 900 s)` con motivo 6. Nel **gruppo CQ non c'è ricerca a calendario**.

### 4.3 Conseguenze pratiche (alcune viste nei log, altre dedotte)
- **Visto nei log (13/12, mobile IU5HJU):** una sessione finisce alle 22:01:27; **30 s dopo** (fallback) la ricerca parte e dopo **120 s esatti** compare `R11` alle **22:03:58**, poi `R10` alle **22:05:58** (e così le 21:55:48 e le 21:57:48): è il calendario, a blocchi da 120 s. Anche il nodo era a R11 alle 21:55 e il primo invio della serata fallì perché l'HELLO a R10 non fu sentita per 107 s.
- **Conseguenza:** una mobile in Dati che **ha già avuto una sessione** non ascolta più sempre a R10: dopo 30 s di silenzio ruota e passa **fuori da R10** il 25 % del tempo senza TCXO (R11) e il 50 % con il TCXO. Un mittente che manda un HELLO a R10 la trova **solo mentre è a R10**; l'HELLO si ripete (5, 10, 20, 40, 60 s fino a 600 s) quindi prima o poi cade nella finestra, ma può servire **da pochi secondi a più di due minuti** (due minuti = una voce R11 del calendario). **Da decidere:** una mobile in Dati a riposo potrebbe tornare a R10 fisso dopo una sessione (come fa già il nodo con `toRendezvous`, 14/12).
- **Il nodo, rientrando in Dati**, azzera il collegamento (`toRendezvous`, `ca05dce`): prima, con il collegamento «perso» della sessione precedente, la ricerca lo portava a R11 subito e l'HELLO a R10 cadeva nel vuoto.
- **Dopo un ACK del MODE-SET perso** (il ricevitore è già passato al nuovo gradino, il mittente no): i due si perdono, entrambi in calendario, si ritrovano **in ~3 minuti nel modello**; al ritrovamento il mittente **rinegozia** (`dfee767`) invece di ripartire da R10 e salire di un gradino ogni 3 finestre (476 s sulle schede, 947 s nel test prima della correzione).

## 5. Il mittente: come cerca e come si accorda
1. **Primo HELLO sul gradino corrente** della radio (utile per un invio a catena con la stessa stazione, che è ancora lì) e **poi a R10** (`ca05dce`; prima restava a R0 per 86 s dopo una ricezione a R0).
2. **Attese** fra gli HELLO: 5 s × (0,8-1,2), poi 10, 20, 40, 60 s (sempre ×0,8-1,2); **rinuncia dopo 600 s** (motivo 1). Il casuale evita che due mittenti si sovrappongano.
3. **Risposta all'HELLO** con **RSSI/SNR** → livello stimato (`levelDbm`; l'RSSI a 8 bit si ferma a −128 dBm) → **gradino più veloce con 6 dB di margine** (`predictedBest`).
4. **MODE-SET** (fino a 3 volte, ACK) → **PROBE** (8 da R0 a R10, 4 nei gradini più lenti di R10): si accetta con **almeno 75 %**; sotto, **si scende** di un gradino e si riprova (log: R0 5/8 → R1 6/8 → R2…). Il ricevitore passa al nuovo gradino **subito dopo aver mandato l'ACK**.
5. **Trasferimento:** finestre da 16 frame; perdita >25 % → giù di un gradino; <2 % per 3 finestre → su di un gradino (con prova e blocco di 5 finestre se la prova fallisce).
6. **Errore tipico:** l'ACK del MODE-SET si perde → mittente fermo sul gradino vecchio, ricevitore sul nuovo → ricerca (§4) → rinegoziazione.

## 6. Il nodo: una radio, due mestieri (arbitro voce/dati)
Il nodo ha **una radio** per la voce (R5) e per i dati (R10 e gradini negoziati). `NodeRadio` (`node_radio.h`) tiene il modo **Voce** o **Dati**:
- **Voce ha la precedenza.** La radio **non passa ai dati** finché c'è un turno aperto (chiuso 1,5 s dopo l'ultimo pacchetto o dal flag di fine) o un pacchetto da ripetere, o c'è una seconda copia di un testo da mandare.
- **Si passa ai dati** quando il guscio lo chiede (dopo un SÌ a una richiesta, un CQ annunciato, una chiamata a R10, un invio dalla SD) e la voce è libera: `toData()` mette la radio a R10 (`toRendezvous`).
- **Si torna alla voce** quando non serve più (`wantData_` falso e nessun invio): con una **pausa fino a 3 s** (`kLeaveGraceS`) se la stazione deve ancora trasmettere (la **conferma finale** dell'ultimo oggetto: senza questa pausa la mobile chiudeva con motivo 7).
- **In modo Dati il nodo è sordo alla voce**: la voce che passa nel frattempo non la ripete. Limite noto e voluto (la sessione dura 10-60 s).
- **Una cosa alla volta** (`node_shell.h`): ask, chiamata, invio, CQ, inoltro non si sovrappongono; il responder risponde **NO OCCUPATO** se è già impegnato.
- **Tempi visti nei log del 14/12 (nodo → mobile in Dati, gradino R0-R2):** avviso a R5 `07:14:15` → il nodo passa ai dati a R10 `07:14:43` (28 s di R5 senza risposta) → mobile risponde `07:14:51` → R0 `07:15:08` → oggetto in 7 s → il nodo **torna alla voce** 1-2 s dopo la fine.

## 7. La mobile: tre modi e il riavvio
| Cambio | Come | Tempo (log) |
|---|---|---|
| Voce standard ↔ Voce diretta | **a caldo**, senza riavvio | immediato |
| Voce (qualsiasi) → **Dati** | **riavvio** (`switchMode(0)`) | riavvio→radio pronta a R10 circa **3 s**, Bluetooth ricollegato dopo altri circa **3 s** |
| Dati → Voce | riavvio | circa 4 s |
| Accensione / reset | parte in **Voce standard** | |
| Riavvio software | **mantiene** il modo | |
**Perché il riavvio:** la voce occupa circa 167 kB di RAM (Codec2 + audio + nodo di voce) e le immagini hanno bisogno del buffer di ricezione da 32 kB: non entrano insieme ([snellimento-firmware.md](snellimento-firmware.md)).
**Dopo un SÌ in Voce** la scheda manda la risposta a R5 (due copie), poi si riavvia in Dati: dal SÌ alla radio pronta circa **5 s**, e il nodo (o il mittente) riprova l'HELLO a **intervalli di 5-10 s**, quindi la prima HELLO può cadere durante il riavvio: nel caso del 22:00 del 13/12 (firmware vecchio) il nodo sentì la mobile circa **11 s dopo che era pronta**, perché l'HELLO successivo cadde dopo l'intervallo di attesa.

## 8. Punti aperti e difetti noti di questa parte
1. **Ricerca a calendario a riposo nelle mobili in Dati** (§4.3): dopo una sessione l'ascolto a R10 scende al 75 % del tempo (senza TCXO) o al 50 % (con TCXO). Da decidere se tornare a R10 fisso per le mobili a riposo (come il nodo).
2. **Fase R5 di 28 s sprecata** con la destinataria in Dati (§6): accorciarla, oppure far sapere al nodo in che modo è la mobile.
3. **Nodo sordo alla voce** durante i dati: accettato; la soluzione allo studio è il nodo a riposo a R10 con HELLO di sveglia ([hello-r10-nodo-v3.md](hello-r10-nodo-v3.md)); la finestra periodica è stata tolta.
4. **Il fallback minimo di 30 s e la sosta minima di 120 s** sono valori di partenza non tarati sul campo.
5. **Il gruppo CQ non ha la ricerca a calendario**: se si perde il collegamento in un CQ di gruppo l'invio fallisce (motivo 6).
6. **Misure vere dei gradini lenti** (R11-R14, FSK 150 kbit/s): le sensibilità sono formule dello studio, non misure; vedi [prova-gradini-lenti.md](prova-gradini-lenti.md).

## 9. Come leggere i log di gradino
- `[gradino] Rn (LoRa|FSK)` della mobile: **cambio di gradino**; con «, invio in corso» durante un invio. Una sequenza `R10 → R11 → R10` a distanza di **120 s** è la ricerca a calendario a riposo.
- `[invio] Cerco il destinatario - HELLO R10 LoRa` poi `Misuro il livello` (risposta all'HELLO arrivata), `Passo a Rn`, `Provo Rn: x su 8`, `Invio a Rn`.
- **Diario della negoziazione del nodo (14/12/2026, dal log del CQ):** in modo DATI il nodo scrive, con l'ora in secondi, `[nodo T] gradino Rn (LoRa/FSK)`, `[nodo T] negoziazione: livello stimato …, gradini comuni …`, `[nodo T] invio: Cerco il destinatario / Misuro il livello / Passo a Rn / Provo Rn / Rn: N su 8 / Invio a Rn` (gli stessi passi del registro della mobile), `[nodo T] collegamento perso/ritrovato` e `[nodo T] ricezione iniziata/ferma/finita`. **Provato sul PC** (la funzione compila e stampa i passi in una prova con due Station), **non su schede**.
- `[nodo] DATI: radio a Rn …` ogni 5 s: **dove sta la radio del nodo** in modo Dati; `frame sentiti dalla stazione` fermo = nessuno gli parla; `in invio 1` = il nodo ha qualcosa da trasmettere.
- `[radio] modo DATI V3 (gradino R10 …)` / `modo VOCE STANDARD V3 (R5): ripetitore`: i **passaggi di modo** del nodo.
- Un invio che parte a R0 e finisce a R9-R10 lentissimo (476 s) è il difetto dell'ACK perso (corretto il 14/12, mai rivisto dopo); un HELLO che non trova nessuno per decine di secondi con il nodo a R11 è il difetto del calendario (corretto per il nodo il 14/12).
