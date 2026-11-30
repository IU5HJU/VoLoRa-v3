# Modalità di invio V3: punto-punto, CQ di gruppo, via nodo (bozza di progetto)

> **Stato (30/11/2026): bozza, con la prima modalità realizzata sul PC.** Le tre modalità sono volute dall'autore (IU5HJU). **Decisioni del 30/11/2026:** (A) il destinatario viaggia come **opzione in coda a HELLO e OFFER**; (B) CQ con **risposte a turni** (slot dal nominativo); (C) la scelta fra diretto e nodo la fa **il mobile dal rapporto di segnale**. **Fatto sul PC (non provato su schede):** la parte A: opzione 5 (destinatario) in HELLO e OFFER, ricevitori che tacciono se non sono il destinatario né CQ, `tests/sim/test_destinatario.py` e le prove C++ (`test_live`). **Simulatore a tre stazioni fatto** (`tools/sim_immagini3.py`, risultati in [simulatore-immagini.md](simulatore-immagini.md)): oggi due ricevitori alla pari non consegnano mai; con il destinatario indicato la terza stazione non disturba. **CQ di gruppo a turni (B) fatto nel riferimento Python e nel simulatore** (`tools/img_proto.py`, `tests/sim/test_cq_gruppo.py`, risultati in [simulatore-immagini.md](simulatore-immagini.md)); **non ancora nel firmware C++**. **Non fatto:** C (via nodo), il terminale nascosto nel simulatore.

## 1. Perché serve separarle
Il protocollo immagini ([protocollo-immagini.md](protocollo-immagini.md)) è nato **punto-punto**: i frame HELLO, OFFER e DATA portano la sessione e il nominativo del **mittente**, ma **nessun destinatario**. Con due schede in ascolto, **tutte e due** rispondono a ogni richiesta (HELLO, MODE-SET, OFFER, DONE) dopo lo stesso tempo (0,15 s) e le risposte si sovrappongono; il mittente ritrasmette in base a una sola mappa di pezzi. Il campo "destinatario" della pagina del telefono (e `BEGIN` del Bluetooth) c'è già, con **CQ** come valore di partenza, ma **il firmware oggi non lo usa**.

## 2. Le tre modalità

| | **A. Punto-punto** | **B. CQ di gruppo** | **C. Via ripetitore o nodo** |
|---|---|---|---|
| Destinatario | un nominativo | `CQ`: tutti quelli in ascolto | un nominativo (o CQ) lontano o non sentito |
| Chi risponde | solo il destinatario | **[da decidere]** | il nodo (punto-punto con il nodo), poi il nodo instrada |
| Stato | **c'è** (fra due schede, senza controllo del destinatario) | non c'è | non c'è (lato mobile e lato nodo) |

### A. Punto-punto (come funziona ora, più il destinatario)
Il comportamento di oggi **non cambia**: incontro a R10, scelta del gradino, finestre, ritrasmissione selettiva, DONE. Si aggiunge **solo il controllo del destinatario**:
- l'operatore inserisce il **CALL del destinatario**; HELLO e OFFER lo portano (proposta: come **opzione in coda**, flag 128 già previsto, tipo nuovo; una stazione V3 vecchia la ignora);
- una stazione risponde **solo se il destinatario è il suo nominativo** (o `CQ`); le altre **tacciono** (e oggi non memorizzano niente: la copia passiva da parte di chi ascolta sarebbe una funzione della consegna a gruppo, punto B);
- nessun cambio ai frame DATA (a R14 ogni byte costa tempo in aria).

### B. CQ di gruppo
Un solo invio per tutti quelli che ascoltano. Il problema è il **canale di ritorno**: se tutti rispondono con STATUS, si sovrappongono. Strade possibili **[da decidere]**:
1. **Senza ritorno (puro broadcast).** I ricevitori non trasmettono. Il mittente manda l'oggetto più volte, o con parità/fontana ([mesh-v3.md](mesh-v3.md), punto 8) per coprire le perdite; si sceglie il gradino da un solo HELLO. Semplice e senza collisioni, ma **nessuna conferma** e tempo in aria maggiore.
2. **Risposte a turni (slot dal nominativo).** Come già deciso per le OFFERTE del mesh (26/11/2026: slot dal nominativo, 8 slot): ogni ricevitore risponde con STATUS nel suo slot; il mittente ritrasmette **l'unione** dei pezzi mancanti. Dà conferma e recupero, costa più tempo di finestra e vale fino a circa 8 ricevitori per volta.
3. **Mista.** Il mittente non aspetta tutti: i ricevitori rispondono a turni solo per **chi manca di più**, il resto è ripetizione.
Per tutte: a quale gradino si parla? Il collegamento va scelto sul **ricevitore peggiore** o su quello migliore **[da decidere]**.

### C. Via ripetitore o nodo
Due casi, voluti dall'autore:
1. **Punto-punto verso un nodo in ascolto.** Il mobile invia al nodo come in A (il destinatario nel frame è il nodo); **il nodo instrada nella rete e ritrasmette in broadcast** verso il destinatario finale. Serve un **secondo nominativo** (destinatario finale) nell'OFFER e il nodo che lo accetta e lo instrada (oggi il nodo V3 non è nel firmware mobile).
2. **Quando conviene il nodo rispetto al diretto:** (a) mittente e destinatario sentono entrambi il nodo **ma non si sentono fra loro**; (b) l'ascolto del nodo è **migliore** di quello diretto (gradino più veloce con 6 dB di margine). La decisione è automatica dal rapporto di segnale scambiato nel polling ([mesh-v3.md](mesh-v3.md), punti 6-7); la ripetizione a più stazioni insieme (gruppo a turni dall'orologio, veto del destinatario) è già disegnata nel punto 8b.

## 3. Che cosa va fatto, in ordine
1. **A.** *Fatto sul PC:* destinatario in HELLO e OFFER (opzione), controllo nelle stazioni, risposta solo se destinatario o CQ; riferimento Python, nucleo C++, ponte Bluetooth (il campo "destinatario" della pagina e dell'app ora conta). *Fatto:* simulatore con tre stazioni sul canale. *Resta:* prova su schede vere.
2. **Misura sul simulatore del caso attuale con due ricevitori** (collisioni delle risposte) per avere i numeri prima/dopo.
3. **B.** *Fatto sul PC* (riferimento Python e simulatore). *Resta:* firmware C++ (ricevitore a slot, mittente di gruppo, vettori), ponte Bluetooth/pagina (`CQ` ora fa il gruppo), prova su schede.
4. **C.** Secondo nominativo nell'OFFER, comportamento del nodo (instradamento e broadcast), scelta diretto/nodo; si appoggia al mesh già in bozza.

## 4. Decisioni e punti aperti
- **Allineamento al Mesh (30/11/2026):** sovrapposizione anche a 2 salti, selettiva coordinata nel punto-punto e fontana nel CQ, riserva attiva nel GRUPPO, soglie 6 dB (catene) e 3 dB (CQ): [allineamento-mesh.md](allineamento-mesh.md).
- **A (deciso, fatto sul PC):** destinatario come opzione 5 in HELLO e OFFER (nominativo ASCII maiuscolo, 1-12 caratteri; `CQ` = tutti). Una stazione risponde solo se è il destinatario o se è `CQ` (come prima, finché non c'è la consegna a gruppo); senza l'opzione si risponde come prima. Le ultime 4 sessioni destinate ad altri si ricordano e si ignorano (MODE-SET, PROBE, DATA, DONE). **Limite noto:** una stazione che non ha sentito né l'HELLO né l'OFFER e sente solo un MODE-SET di una sessione mai vista risponde ancora (come prima).
- **B (deciso e fatto sul PC, 30/11/2026):** HELLO CQ con 8 slot e giri (opzione 6: n slot e giro; i già sentiti tacciono: opzione 7 con i nominativi); l'OFFER porta l'elenco dei partecipanti (opzione 7) e **la posizione nell'elenco è lo slot** di ogni ricevitore; massimo **8** partecipanti; gradino scelto sul **partecipante che sente peggio**; ACCEPT, MODE-ACK, PROBE-REPORT e STATUS a slot; il mittente ritrasmette l'**unione dei pezzi mancanti**; chi non risponde per 3 finestre esce; chi **rifiuta tace** (decisioni dell'autore). **Limiti noti del primo modello:** niente ricerca a calendario nel gruppo (se si perde il collegamento fallisce), il gradino si può solo abbassare dopo l'inizio, l'incontro a slot costa 24-60 s (conviene con segnale debole e molti ricevitori, non con pochi e forti). **[da decidere]:** meno slot o risposte più corte all'incontro per abbassare il costo; ascolto del canale prima dello slot ("chi sente uno già in onda aspetta il primo libero", come per le OFFERTE del mesh).
- **B, versione a 4 con media ponderata (deciso il 30/11/2026, fatto nel riferimento Python e nel simulatore):** gruppo da **4**; gradino dalla **media ponderata del margine**; fuori chi ha meno di 6 dB a quel gradino; dopo l'invio il mittente ricorda la **migliore e la peggiore** fra le rimaste e **l'operatore conferma dal telefono** il ritentativo (prima la migliore, poi la peggiore, punto-punto). **Risultato del simulatore:** così com'è serve 3,6 stazioni su 4 e **tutte e 4 solo in 18 prove su 30**; la causa sono i pesi sul margine (escludono 2,4 stazioni su 4 in media) e le stazioni intermedie mai riprovate. **Deciso il 30/11/2026 (valori di partenza):** pesi **sul più debole**, dentro con almeno **3 dB**, ritentativo alla migliore e alla peggiore: 4/4 in 30 prove su 30 e la più veloce (2 minuti contro 4,6 della prima versione). Le altre varianti restano selezionabili (`Sender.GROUP_WEIGHT`, `GROUP_INSIDE_DB`, `RETRY_ALL`). Tabella in [simulatore-immagini.md](simulatore-immagini.md).
- **C (deciso: sceglie il mobile dal rapporto di segnale, da realizzare):** serve il secondo nominativo (destinatario finale) nell'OFFER e il comportamento del nodo (instradamento e broadcast). **[da decidere]:** soglia fra diretto e nodo (di partenza: il nodo se il destinatario non si sente, o se il nodo dà un gradino più veloce con 6 dB di margine).
