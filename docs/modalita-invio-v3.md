# Modalità di invio V3: punto-punto, CQ di gruppo, via nodo (bozza di progetto)

> **Stato (30/11/2026): bozza.** Le tre modalità sono state volute dall'autore (IU5HJU) il 30/11/2026; i punti segnati **[da decidere]** si decidono insieme. **Oggi è realizzata e provata su schede vere solo la prima, e solo fra due schede**; le altre due non sono nel firmware. Il simulatore a due stazioni non ha mai provato tre stazioni sullo stesso canale.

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
- una stazione risponde **solo se il destinatario è il suo nominativo** (o `CQ`); le altre **tacciono** ma possono ascoltare in modo passivo;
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
1. **A.** Destinatario in HELLO e OFFER (opzione), controllo nelle stazioni, risposta solo se destinatario o CQ; riferimento Python, vettori, nucleo C++, simulatore a tre stazioni (una non destinataria che tace).
2. **Misura sul simulatore del caso attuale con due ricevitori** (collisioni delle risposte) per avere i numeri prima/dopo.
3. **B.** Dopo la scelta della strada sopra, simulatore a N ricevitori e poi firmware.
4. **C.** Secondo nominativo nell'OFFER, comportamento del nodo (instradamento e broadcast), scelta diretto/nodo; si appoggia al mesh già in bozza.

## 4. Da decidere
- **A:** il destinatario viaggia come opzione in coda a HELLO e OFFER (proposta), o altro?
- **B:** puro broadcast, risposte a turni o mista? Gradino scelto sul ricevitore peggiore o sul migliore? Un ricevitore CQ deve poter rifiutare (memoria, dimensione)?
- **C:** chi sceglie diretto o nodo: il mobile automaticamente dal rapporto di segnale, oppure l'operatore?
