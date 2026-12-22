# Gli invii di VoLoRa V3: il quadro completo (stato al 14/12/2026)

Questo documento è il **riferimento unico** per come una mobile, il telefono e il nodo si passano **testi, file piccoli e immagini** (nel progetto «immagine» vale anche per i piccoli file e i testi: stesso percorso, cambia solo il tipo 0/1/2). Riassume e **sostituisce dove sono in contrasto** le sezioni sparse di [modalita-invio-v3.md](modalita-invio-v3.md) (bozza del 30/11), [guida-nodo-v3.md](guida-nodo-v3.md) (sezioni del 12-14/12) e [allineamento-mesh.md](allineamento-mesh.md). I dettagli di protocollo (frame, gradini, simulatori) restano nei loro documenti: qui c'è **la logica**, **i tempi** e **che cosa è provato**.

**Regola di lettura.** *Provato su schede* = visto nei log o dichiarato dall'autore (IU5HJU). *Provato sul PC* = test, simulatore o scheda finta, mai in aria. Quello che non è in nessuna delle due righe **non è stato provato**.

---

> **Aggiornamento 22/12/2026 — i testi corti non seguono piu' questo quadro.** Un testo fino a 140 byte UTF-8 (150 ASCII con la spunta «compatibile MeshCom») e' ora un **messaggio autonomo MSG** con ACK per i diretti e senza ACK per il CQ, senza avviso a R5, ricerca HELLO, negoziazione e dati: vedi [messaggi-testo-v3.md](messaggi-testo-v3.md) (tabella §6). **Le sezioni 3, 4 e 5 qui sotto valgono ancora per immagini, file, vocali e testi lunghi (fino a 1 kB)**; i tempi di CQ di testo di 80-132 s citati nel documento sono quelli che hanno portato alla scelta. Il formato e' provato solo sul PC. Obiettivo futuro: lo stesso messaggio anche sulla rete MeshCom con una spunta ([meshcom-v3.md](meshcom-v3.md) §9).

## 1. Gli attori e i modi

| Attore | Che cos'è | Dove sta l'oggetto |
|---|---|---|
| **Telefono** (pagina web o app Android) | tastiera, fotocamera, compressione, **buffer dell'oggetto intero**, pannelli di avviso e di reinvio | in RAM del telefono |
| **Mobile** (T3, T-Beam, Heltec) | la scheda radio, collegata al telefono con il Bluetooth LE; **non ha SD** e poca RAM: chiede l'oggetto al telefono a blocchi da 1 kB | 3-8 kB di cache |
| **Nodo** (T3 con SD, `IU5HJU/N`) | conserva gli oggetti sulla SD, li consegna con ritentativi, ridistribuisce i CQ, li passa agli altri nodi via reflector | file `/oggetti/<id>.bin` (+ `.txt` con mittente, destinatario, tipo) |
| **Reflector** | server UDP che collega i nodi (voce e oggetti fra nodi) | non conserva niente |

**Modi della mobile** (si cambia con riavvio, tranne voce standard ↔ voce diretta): **Voce standard** (Codec2 3200 a R5, in ascolto a R5), **Voce diretta**, **Dati** (immagini; la radio ascolta a **R10**, il gradino di incontro). Una mobile in Voce non ha RAM per le immagini; una in Dati non sente la voce né i testi a R5. **Questa asimmetria è la causa di quasi tutta la complessità qui sotto**: per raggiungere chi è in Voce serve un avviso a R5, per raggiungere chi è in Dati serve parlare a R10.

**Gradini** (`docs/scala-modi.md`): R0-R2 FSK (150/100/50 kbit/s), R3-R14 LoRa; R5 = voce standard e testi; **R10 = incontro** (LoRa 125 kHz SF12). Gli oggetti partono sempre con HELLO a R10 e poi salgono (negoziazione, §6).

## 2. I quattro percorsi

| Percorso | Chi manda → chi riceve | Quando si usa |
|---|---|---|
| **A. Diretto a un nominativo** | mobile → mobile | le due si sentono |
| **B. CQ** | mobile → tutte quelle in ascolto (e il nodo) | a tutti in zona |
| **C. Via nodo** | mobile → nodo → (mobile destinataria, o altro nodo → mobile) | le due non si sentono, ma sentono lo stesso nodo (o un altro nodo) |
| **D. Fra nodi, via reflector** | nodo → reflector → nodo | il destinatario è sotto un altro nodo |

La scelta la fa **l'operatore dall'app**: campo *Destinatario* (nominativo o `CQ`), campo *Via nodo* (vuoto = diretto), casella *NET* (visibile con un VIA: il nodo può usare anche Internet).

## 3. A: invio diretto a un nominativo (mobile in Dati)

Il telefono manda `C_BEGIN` con il destinatario. La scheda non parte subito (dal 14/12/2026):
1. **Avviso a R5** (`data_dialog.h` `beginDirect`, `live_bridge.h` `setDirectAskHook`, `main_mobile.cpp` `directAsk`): la radio va a R5 per pochi secondi e manda «V3 A>B IMG 10KB» in due copie a 1 s. Serve a **chi è in Voce**, che altrimenti non sentirebbe mai l'HELLO a R10.
2. **Attesa 10 s** (`kDirectWaitS`) una risposta: **SÌ** → l'HELLO parte dopo **2,5 s** (`kGoDelayS`: la seconda copia del SÌ e il cambio di gradino non devono far perdere il primo HELLO); **NO** → l'invio non parte (il telefono riceve `ERR_ASK_NO`, 12); **nessuna risposta** → l'HELLO parte **comunque** (chi è in Dati ascolta a R10 e non può aver sentito R5).
3. Telefono: la scheda risponde `ERR_ASKING` (11), poi `ERR_ASK_GO` (14); **il telefono rimanda lo stesso `C_BEGIN`**, che stavolta passa.
4. **HELLO a R10 → negoziazione → trasferimento** (§6).

**Chi riceve in Voce:** sente l'avviso (3 toni che salgono, ripetuti ogni 8 s, vibrazione e notifica sul telefono), preme **PTT = SÌ** o risponde dal telefono (`AVVISO SI` / `AVVISO NO`); la risposta esce a R5 in due copie, poi la scheda **si riavvia in modo Dati** (circa 3 s dal riavvio alla radio pronta; il Bluetooth si ricollega dopo altri 3 s) e riceve.
**Chi riceve in Dati:** non sente l'avviso; risponde all'HELLO a R10.

*Provato su schede (log del 14/12, 07:21):* avviso diretto a una destinataria in Voce → SÌ dal telefono → riavvio in Dati → ricevuto: dal SÌ all'oggetto circa 17 s. Invii diretti fra due mobili in Dati: 9-14 s. *Costo:* con la destinataria in Dati l'avviso costa **10 s in più**.

## 4. B: CQ

### 4.1 Il mittente
- **Avviso a R5** «V3 A>CQ IMG 10KB 20S» (`beginDirect` con destinatario `CQ`), poi **20 s** di attesa fissa (`kCqAnnounceS`: nessuna risposta in aria, chi vuole ricevere agisce con i tasti), poi HELLO. *Provato su schede (07:20):* 20 s, poi «[avviso] fatto: parte l'HELLO a R10».
- **CQ di gruppo a slot** (`Station::startSend` accende `Sender::setGroup(8)` per il destinatario `CQ` esplicito, senza VIA; commit `b8f6f3d`): prima il CQ viaggiava come punto-punto verso un destinatario chiamato «CQ» e **tutti i ricevitori rispondevano nello stesso istante** (in aria uno solo entrava: il nodo sì, IZ5FSN no). Ora:
  - **HELLO a giri** con 8 slot (lo slot dipende dal nominativo); chi ha già risposto tace (lista dei sentiti nell'HELLO);
  - l'**OFFER porta l'elenco dei partecipanti** (massimo 8; la posizione nell'elenco è lo slot di ognuno);
  - **PROBE, MODE-SET, ACCEPT e STATUS a slot**: ognuno misura e risponde nel suo turno;
  - il **gradino lo decide la media ponderata sul più debole** (`weightedSplit`, `group_tx.h`): pesa di più chi ha meno margine; **dentro chi ha almeno 3 dB** a quel gradino; **fuori** gli altri (non ricevono e tacciono);
  - il mittente ritrasmette l'**unione dei pezzi mancanti**; chi non risponde per **3 finestre** esce dal gruppo;
  - se tutti escono: motivo **8** (CQ di gruppo senza partecipanti); se si perde il collegamento: motivo **6** (nel gruppo **non c'è la ricerca a calendario**).
  - *Costo noto:* l'incontro a slot costa **24-60 s**, non conviene con un solo ricevitore forte; con un destinatario **vuoto** (non `CQ`) l'invio resta punto-punto.
  - *Valori decisi il 30/11/2026 (simulatore, 30 prove su 30 a 4 stazioni, 2 minuti):* pesi sul più debole, dentro con 3 dB, ritentativo alla migliore e alla peggiore (`docs/simulatore-immagini.md`).

### 4.2 Il reinvio alla migliore e alla peggiore (dal telefono)
A fine invio di gruppo il mittente ricorda, fra le stazioni **rimaste senza oggetto** (fuori dalla media, uscite, senza DONE), quella con la **copertura migliore** e quella con la **peggiore** (`Sender::retryTargets`). La scheda manda al telefono **E_RETRY** (`0x95`: oggetto, quante, per ognuna lunghezza e nominativo, la migliore per prima). La pagina mostra «Non hanno ricevuto tutto: X (la meglio sentita) e Y (la peggio sentita)» con **«Riprova a X» / «Riprova a Y»**: **l'operatore conferma**, e il pulsante manda lo stesso oggetto **punto-punto** a quella stazione (percorso A, con il suo avviso). Si parte dalla migliore. *Provato sul PC* (`test_live`, `run_telefono.js`). *Non su schede.*

### 4.3 Il nodo nel CQ
- **Il nodo è un partecipante come gli altri**: all'avviso CQ passa ai dati dopo i secondi annunciati, risponde nel suo slot, la sua misura (in altura, buona copertura) entra nella media.
- **Non tiene l'immagine per sé e non la butta** (`c42b2fb`): un CQ diretto non porta il destinatario finale (l'opzione 10 c'è solo con il VIA) e prima il nodo lo cancellava come «per il nodo stesso» (log del 14/12, 07:20: «oggetto 20 cancellato dalla SD»). Ora, se l'OFFER è per `CQ` e manca il finale, il nodo lo conserva come **oggetto per CQ** (`fin = "CQ"`, `NodeData::poll`).
- **Ridistribuisce una volta**: avviso in voce «V3 N>CQ IMG nKB 20S», 20 s, **una sola trasmissione** (anch'essa CQ di gruppo) a chi in zona non l'ha avuta, poi lo cancella. Se il CQ non parte entro 5 minuti (`kCqStartMaxS`) si lascia perdere.
- **Reinvio automatico del nodo** (`e502ee8`): a fine di quella trasmissione le stazioni **rimaste senza oggetto** (escluso il mittente originale e il nodo) diventano **invii punto-punto dello stesso oggetto, una alla volta, prima la meglio sentita, poi la peggio sentita** (`Ports::cqRetryTargets`, `Store::retarget`, `Shell::runCqSend`/`release`). Ognuna segue la regola di ogni consegna a un nominativo (§5.3: avviso a R5 poi R10, SÌ, ritentativi a scalare, «consegnato a …» al mittente se si fa risentire). L'oggetto si cancella dalla SD solo dopo l'ultima. *Non c'è un operatore: decide il nodo.* *Provato sul PC* (`test_node_shell` `cqRetryAuto`, `test_node_radio` `cqDirect`). *Non su schede.*
- Un CQ **via nodo** (VIA = nodo, destinatario `CQ`, opzione 10) segue la stessa strada: conservato, avviso, 20 s, una trasmissione, cancellato.

## 5. C: via nodo

### 5.1 Da A al nodo (la mobile in Dati)
1. Il telefono manda `C_BEGIN` con destinatario finale B e VIA = N (+ opzione 11 «solo radio» se NET è spento).
2. **Dialogo con il nodo a R5** (`data_dialog.h`): «V3 A>N IMG 9KB» in due copie; attesa fino a 20 s, una ripetizione a 8 s. Il nodo risponde **SÌ** (o **NO** con il motivo PIENO, OCCUPATO, GRANDE, TIPO) con il suo risponditore (`node_responder.h`: quota per mittente, spazio sulla SD, un solo oggetto per volta).
3. Dopo il SÌ la mobile aspetta **2,5 s**, poi **HELLO a R10 al nodo** (opzione 5), OFFER con destinatario finale B (opzione 10); `ERR_ASK_GO` al telefono come in §3.
4. N riceve sulla SD, **verifica il CRC**, e la **conferma finale** all'ultimo pezzo esce prima che il nodo torni in voce (`kLeaveGraceS` 3 s: senza questa pausa la mobile chiudeva con motivo 7).
*Provato su schede:* dialogo A↔N, invio A→N (15 s dopo le correzioni), conferma finale al 100 %.

### 5.2 Dove si ferma l'oggetto sul nodo
`/oggetti/<id>.bin` (+ `<id>.txt`: mittente, destinatario, tipo, entrata/uscita, solo radio). La **memoria dell'archivio è in RAM e si perde al riavvio**: dopo un riavvio il file resta ma il nodo **non riprende i ritentativi** (da decidere). Scadenza **7 giorni** (`kExpiryS`). La pagina di rete del nodo (`http://<ip>/`, utente `volora`) elenca, apre, scarica, carica e può far partire una consegna di prova («Invia a …»).

### 5.3 Dal nodo alla destinataria B
Il nodo ritenta **a scalare**: subito, poi ogni **10 minuti** per sei volte, poi **20, 40 … fino a un giorno** (`gapAfter`); il ritorno di Internet fa ritentare se l'ultimo tentativo è più vecchio di un minuto.
Ogni tentativo: se B è stata **«sentita» di recente** (10 minuti, `kHeardS`) il nodo le manda l'avviso a R5 e si ferma lì se non risponde; se **non** lo è, **la chiama da solo** (`coldCall`) con questa sequenza:
1. **Avviso a R5** «V3 N>B IMG 9KB A» (con il mittente originale): due copie, ripetizione a 8 s, attesa 20 s → **28 s** in tutto. Lo sente **solo chi è in Voce**.
2. Se nessuna risposta: **lo stesso avviso a R10** (il nodo passa ai dati, due copie, attesa 45 s, ripetizione a 20 s): lo sente **chi è in Dati**.
3. **B risponde SÌ** (PTT o `AVVISO SI` dal telefono) o NO; un NO riprova fra 10 minuti. *Se B è in Voce*: la risposta esce a R5, B si riavvia in Dati (~3 s).
4. Dopo il SÌ il nodo aspetta **2,5 s** (`kGoDelayS`, stato `GoWait`) e fa partire **HELLO → negoziazione → trasferimento** a B. Se B non risponde all'HELLO in **90 s** (`kHelloGiveUpS`) il nodo lascia perdere e torna in voce.
5. A consegna riuscita il nodo, **quando risente il mittente**, gli manda «A: consegnato a B», poi cancella l'oggetto.
*Tempi misurati* (due mobili in Dati, 23:14-23:18 del 13/12): **59 s** dall'avviso all'oggetto, di cui **28 s persi a R5** (B in Dati non sente R5), 2-3 s l'avviso a R10, 5-6 s la decisione, 16-17 s dal SÌ al primo trasferimento, 6-7 s di dati. *Con la destinataria in Voce* l'avviso a R5 finisce alla prima risposta (dal SÌ alla radio pronta ~5 s). *Provato su schede:* avviso del nodo in Voce e in Dati, SÌ da PTT e dall'app, ricezione completa.

### 5.4 Il nodo conosce le mobili: i «sentiti»
Il nodo tiene una **rubrica dei sentiti** (10 minuti): nominativo di ogni TESTO V3 o pacchetto V2 sentito a R5 **e, dal 14/12, di ogni testo a R10 e del mittente di una sessione dati** (`NodeData::takeHeard`). Serve a decidere se chiamare B e, per il percorso D, a **annunciare al reflector** le stazioni di cui il nodo è «gateway». *Limite:* una mobile in Dati che non trasmette mai non è sentita da nessuno.

## 6. La negoziazione e il trasferimento (sotto A, B, C)
*I turni di ascolto, i gradini R5/R10, la ricerca a calendario e l'arbitro voce/dati del nodo sono spiegati in [ascolto-gradini-turni-v3.md](ascolto-gradini-turni-v3.md).*
1. **HELLO a R10**: il **primo** HELLO esce dove la radio si trova (utile per un invio a catena con la stessa stazione); **se nessuno risponde, i successivi vanno a R10** (`ca05dce`: prima restavano a R0 per 86 s). Attese 5 s×(0,8-1,2), poi 10, 20 … 60 s, fino a 600 s (motivo 1).
2. **Misura del livello** dalla risposta (RSSI/SNR) → **il gradino più veloce con 6 dB di margine** → **MODE-SET** (ACK) → **PROBE** da 8: si accetta con almeno **75 %** (`kProbeOk`); altrimenti si scende di un gradino (visto in log: R0 5/8 → R1, R1 6/8 → R2…).
3. **OFFER/ACCEPT**, **DATA a finestre di 16 frame**, **STATUS** con i pezzi ricevuti, ritrasmissione selettiva; la **perdita sopra il 25 %** fa scendere, **sotto il 2 % per 3 finestre** fa salire (un gradino alla volta, con prova).
4. **DONE**: l'ultima conferma deve arrivare (altrimenti motivo 7).
5. **Perdita del collegamento** (ACK del MODE-SET perso, silenzio): il mittente entra in **ricerca a calendario** (HELLO sui gradini del calendario, ricevitore con lo stesso timer) e, ritrovato l'altro, **rinegozia il gradino con il livello della risposta** (`dfee767`; prima ripartiva da R10 e saliva di un gradino ogni 3 finestre: 476 s sulle schede, 947 s nel test, fermo a R7). Dopo un OFFER senza risposta **non** si rinegozia (il collegamento era buono).
6. **Il nodo, rientrando in Dati**, azzera il collegamento (`toRendezvous`): prima la ricerca a calendario lo portava a **R11** e l'HELLO a R10 della mobile cadeva nel vuoto per 107 s.
*Provato su schede (log del 14/12, dopo le correzioni):* quattro invii fra mobili e nodo, 9-14 s, nessuna caduta a R10, nodo sempre a R10 dopo il SÌ. *La causa dell'ACK perso resta una deduzione dai log del 13/12.*

## 7. D: fra nodi, via reflector (testi, file piccoli, immagini)
- **Quando:** il nodo ha un oggetto con destinatario finale **non sentito da lui**, è **online** e l'oggetto non è «solo radio» (NET spento nell'app): prova **l'altro nodo** invece di chiamare. Con NET acceso e Internet assente, o senza reflector, resta la consegna radio con i ritentativi.
- **Strada** (`node_net.h`, protocollo **NOBJ**, dentro la busta `REFL_INOLTRO`: il reflector non guarda il contenuto e **non si modifica**): il reflector inoltra al **gateway che ha annunciato di aver sentito il destinatario** (annuncio ogni 30 s, validità 10 minuti; ogni nodo annuncia anche se stesso). **START** (dimensione, CRC32, tipo, mittente, destinatario, NET) → **START_ACK** → **DATA da 200 byte** con finestra di 4 e ripresa dopo 3 s → **ACK cumulativo** (1 = completo e CRC giusto) → il nodo di destinazione **chiama la destinataria** (§5.3) e, a consegna fatta, manda **DELIVERED** (fino a 3 volte) al nodo di origine, che avvisa il mittente.
- **Esiti del reflector:** NON TROVATO (nessun nodo ha sentito il destinatario di recente) o RIFIUTATO fanno **fallire subito** l'invio: il guscio ritenta a scalare. Tempo massimo senza progressi 30 s; un oggetto per volta in invio e uno in ricezione; tetto **64 kB**.
- **Limiti del reflector:** circa **1200 buste al minuto** e **256 kB ogni 10 minuti** per nodo: 3-4 oggetti grandi ogni 10 minuti.
- **Diario sulla seriale del nodo** (`[rete] …`, dal 14/12): annuncio al reflector con l'elenco delle stazioni, inoltro avviato (byte, tipo, sessione), START accettato o rifiutato, esito del reflector, inoltro riuscito o fallito **con il motivo**, oggetto in arrivo e ricevuto (CRC giusto), avviso «consegnato».
- **Nodo finto per il PC** (`tools/nodo_finto.sh`, `tests/nodo_finto_cli.cpp`): secondo nodo senza radio collegato al reflector vero, per provare un invio verso o da un nodo vero **senza la scheda dell'altro operatore**; richiede una riga nuova nel file dei client del reflector (`id chiave nominativo`).
*Provato sul PC* contro il reflector C++ vero su UDP (`test_node_net.py`, `test_nodo_finto.py` anche in CI): testo di 58 byte, file di 900 byte, immagine di 20000 byte, **identici**. **Mai fra due nodi veri né con il reflector di produzione.**

## 8. Tabella dei tempi e dei parametri (valori di partenza, tutti da tarare sul campo)

| Che cosa | Valore | Dove |
|---|---|---|
| Avviso diretto a un nominativo: attesa risposta | 10 s, poi HELLO lo stesso | `kDirectWaitS` (`data_dialog.h`) |
| Avviso CQ | 20 s, poi HELLO | `kCqAnnounceS` (`data_request.h`) |
| Dialogo con il nodo a R5 | 20 s, ripetizione a 8 s | `kAskWaitS`, `kRetryS` |
| Avviso del nodo a R5 / a R10 | 20 s + 8 s / 45 s + 20 s (25 s per passare ai dati) | `node_shell.h` |
| Pausa fra SÌ e HELLO | 2,5 s (mobile e nodo) | `kGoDelayS` |
| Rinuncia dopo il SÌ se l'HELLO non risponde | 90 s (nodo) | `kHelloGiveUpS` |
| Mobile destinataria: avviso aperto | 20 s dall'ultima copia; ripetizioni ignorate 40 s dopo la risposta | `kPendingS` |
| «Sentita» | 10 minuti | `kHeardS` |
| Ritentativi del nodo | subito, 6 × 10 min, poi ×2 fino a 1 giorno; NO → 10 min | `node_store.h`, `kAskAgainS` |
| Scadenza di un oggetto sulla SD | 7 giorni | `kExpiryS` |
| CQ del nodo | parte entro 5 minuti dall'arrivo, una sola volta | `kCqStartMaxS` |
| Prova di un gradino | 8 PROBE, accettato con 75 % | `kProbeCount`, `kProbeOk` |
| Margine per salire / perdita per scendere | 6 dB / 25 % (sopra), 2 % × 3 finestre (sotto) | `img_proto.h` |
| Gruppo | fino a 8, dentro con 3 dB, 3 finestre di silenzio per uscire | `group_tx.h`, `kGroupMax` |
| Inoltro fra nodi | finestra 4, chunk 200 B, 3 s di ripresa, 30 s senza progressi | `node_net.h` |
| Oggetto | testo ≤ 1 kB, tutto ≤ 64 kB | `kMaxObject` |

## 9. Codici da sapere (per leggere i log e l'app)
- **Il mittente non riceve indietro il proprio CQ (14/12/2026, log del CQ da IU5HJU via nodo):** il nodo ridistribuisce il CQ con un CQ di gruppo e la mobile che lo aveva mandato, in ascolto a R10, rispondeva e se lo riceveva (e ritentava). Ora ogni stazione ricorda dimensione e CRC32 dell'ultimo oggetto che ha mandato (`Receiver::setOwnObject`, chiamato da `Station::startSend`) e **non risponde all'OFFER dello stesso oggetto**. Provato sul PC (`tests/test_node_radio.cpp`, `cqOriginator`); **non su schede**. Resta da capire dal log del nodo perché le sessioni verso quella mobile si fermavano dopo la negoziazione (vedi sotto).
- **Invio con la mobile in modo Voce (14/12/2026):** premendo «Invia» la pagina porta la scheda in modo Dati (`MODO DATI`, riavvio di circa 10 s), aspetta il ricollegamento e rimanda l'invio da sola (dettagli in `docs/ble-telefono.md`). La scheda poi resta in Dati. Provato sul PC con la scheda finta, non su schede.
- **Errori del Bluetooth** (`E_ERR`): 1 occupata, 2 troppo grande, 4 manca la posizione, 5 frame errato, 7 tipo, 8 oggetto sconosciuto, 9 manca il nominativo, 10 modo Voce, **11 sto chiedendo** (avviso in corso), **12 la destinataria ha detto NO**, **13 nessuna risposta**, **14 via libera: rimanda il BEGIN**.
- **Motivo di fine invio** (`E_DIAG`, riga `[prova] fine invio`): 0 consegnato; 1 nessuna risposta all'HELLO; 2 negoziazione fallita; 3 offerta non accettata; 4 tempo massimo; 5 nessun progresso; 6 collegamento perso e non ritrovato; 7 conferma finale non arrivata; **8 CQ di gruppo senza partecipanti**; 100 telefono sparito; 101 annullato; 102 NO alla richiesta in voce; 103 nessuna risposta alla richiesta in voce (102 e 103 compaiono solo con la mobile in **modo Voce**; in Dati un NO o la mancata risposta all'avviso arrivano al telefono come `E_ERR` 12 e 13).
- **Righe del log della mobile:** `[dialogo]` (avviso al nodo), `[avviso]` (avviso ricevuto o diretto: «fatto: parte l'HELLO a R10», «nessuna risposta»), `[invio]` (fasi della negoziazione con «Provo Rn: x su 8»), `[gradino]`, `[prova]` (inizio e fine), `[ricevuto]`. **Del nodo:** `[nodo] TESTO V3 sentito/trasmesso`, `[nodo] DATI: radio a Rn …` ogni 5 s, `[radio] modo …`, `[rete] …`, `[nodo] oggetto n cancellato dalla SD`.

## 10. Che cosa è provato

| Parte | Su schede | Sul PC |
|---|---|---|
| Dialogo A↔N a R5, invio via nodo, conferma finale, pagina SD del nodo | **sì** (12-13/12) | sì |
| Avviso del nodo alla destinataria in Voce e in Dati, SÌ da PTT e dall'app, ricezione | **sì** (13/12) | sì |
| Negoziazione dei gradini, discesa da R0, rientro a R10 dei nodi | **sì** (14/12, 4 invii senza cadute) | sì |
| Avviso diretto a un nominativo (destinataria in Voce) e a CQ (20 s) | **sì** (14/12, 07:20-07:21) | sì |
| Notifiche e suoni di ricezione nell'app | **sì** (dichiarazione dell'autore, 14/12) | sì |
| CQ diretto: il nodo conserva e ridistribuisce | **no** (il difetto è stato visto, la correzione no) | sì |
| CQ di gruppo a slot nel firmware, media ponderata | **no** | sì (test_gruppo, vettori) |
| Reinvio alla migliore e alla peggiore (telefono) e reinvio automatico del nodo | **no** | sì |
| Rinegoziazione dopo la perdita di collegamento (ACK del MODE-SET perso) | **no** (il caso non si è più ripresentato) | sì |
| Invio fra due nodi via reflector | **no** | sì (reflector C++ vero, UDP) |
| Grafica Material 3 | **no** (nessun telefono vero) | screenshot a 360-390 px |

## 11. Punti aperti
1. **Prova su schede** del CQ completo (mobile, nodo, una seconda mobile in Dati): attesi nodo e mobile nello stesso gruppo, nessuna immagine buttata, un solo CQ del nodo, reinvio proposto sul telefono.
2. **Prova fra due nodi veri** (`IU5HJU/N` e il nodo di IU5SEK) con una mobile che il secondo nodo abbia sentito; in alternativa il nodo finto sul PC.
3. **Ripresa dei ritentativi del nodo dopo un riavvio** (oggi l'archivio è in RAM).
4. **Fase R5 inutile con la destinataria in Dati** (28 s): proposte in `guida-nodo-v3.md` (accorciarla; la mobile «pronta» al nodo). Non applicate.
5. **Una mobile in Dati ferma non è «sentita»** da nessun nodo (quindi non raggiungibile via reflector): da decidere un annuncio di presenza.
6. **Reinvio del nodo con un solo tentativo per stazione?** Oggi ogni stazione segue i ritentativi a scalare fino alla scadenza di 7 giorni.
7. **CQ di gruppo con un solo ricevitore forte** costa 24-60 s: valutare una scorciatoia (punto-punto se nell'avviso ha risposto uno solo).
