# Studio dell'invio di immagini in modalità CQ: casistiche e piano (30/11/2026)

> **Stato: studio sul PC, nessuna misura, nessuna prova su schede.** L'invio CQ (un'immagine per tutti quelli che ascoltano) è la situazione più complessa del progetto. Questo documento è il **catalogo delle casistiche**, quello che è già studiato e il **piano**. Le conclusioni sono indicazioni dei simulatori, non decisioni; le decisioni dell'autore sono registrate in [modalita-invio-v3.md](modalita-invio-v3.md).

## 1. Che cosa cambia rispetto al punto-punto
Nel punto-punto c'è **una** sessione con **un** ritorno. Con CQ cambiano tre cose: **chi risponde** (e quando, senza sovrapporsi), **a quale gradino si parla** (chi decide quando i livelli sono diversi) e **chi non c'è** (stazioni che entrano o escono, che non sentono altre, che rifiutano). In più, quando i ricevitori **non si sentono fra loro** (terminali nascosti), l'ascolto da solo non basta ([terminali-nascosti.md](terminali-nascosti.md)).

## 2. Le dimensioni da studiare
| Dimensione | Valori da coprire |
|---|---|
| **Topologia** | tutte in vista del mittente · **linea di stazioni** · stella con un nodo ISO al centro · due nodi ISO con mobile in movimento · terminali nascosti · gruppo di ripetitori |
| **Ricevitori** | numero (1, 2-4, fino a 8, ignoto) · livelli (alla pari, sparsi) · rifiutano o accettano · entrano a trasmissione iniziata · escono |
| **Oggetto** | dimensione (testo, miniatura, immagine) · livelli del JPEG progressivo · budget di 10 minuti · consegna parziale |
| **Canale** | perdite indipendenti o correlate · collisioni (cattura a 6 dB) · interferenza esterna · orologio (NTP o GPS) per i turni |
| **Meccanismo** | selettiva con STATUS a slot · gruppo con media ponderata · carosello a fontana · pipeline a turni · ritentativo punto-punto · parità XOR |
| **Esito** | quante stazioni hanno l'oggetto · tempo · aria occupata · equità fra le stazioni · robustezza a perdite di stazioni |

## 3. Casistiche: stato
| Caso | Stato | Dove |
|---|---|---|
| Un mittente, ricevitori tutti in vista, risposte a slot, fino a 8 | **simulato** (tutti serviti; incontro 24-60 s) | [simulatore-immagini.md](simulatore-immagini.md) |
| Gruppo da 4 con media ponderata e ritentativo alla migliore e alla peggiore | **simulato**, valori di partenza decisi il 30/11/2026 | idem |
| Invio indirizzato (punto-punto) con terze stazioni che tacciono | **simulato e nel firmware C++** (non provato su schede) | [modalita-invio-v3.md](modalita-invio-v3.md) |
| Fontana contro selettiva fra mobili; mobile in movimento fra due nodi | **simulato**: la selettiva è migliore con una mobile; la fontana resta per il broadcast a molte | [fontana-mobili.md](fontana-mobili.md) |
| **Linea di stazioni (emergenza, nessun nodo in altura)** | **simulato, primo studio** (par. 4) | questo documento |
| Terminali nascosti nel CQ di gruppo (ricevitori che non si sentono) | **da studiare** | |
| Stella con nodo ISO che rilancia in broadcast; ricezione passiva | **da studiare** | |
| Ingressi e uscite durante l'invio; carosello per chi non si sa chi è | **da studiare** | |
| Consegna parziale (livelli del JPEG) nei gruppi con ricevitori molto diversi | **da studiare** | |
| Collisioni di CQ fra più mittenti nella stessa zona | **da studiare** | |
| Firmware C++ del gruppo (slot, media ponderata, ritentativo) | **da fare** | |

## 4. Linea di stazioni (primo studio, `tools/sim_catena.py`)
**Scenario.** Emergenza: nessun nodo o ripetitore in altura, solo **periferiche lungo una tratta**, tutte sulla **stessa frequenza**. Ogni stazione sente le vicine e, più debole, le seconde e le terze (−10,5 dB al raddoppio della distanza, esponente 3,5). La stazione 0 ha l'oggetto, deve arrivare alla fine (e le intermedie lo ricevono lungo la strada).

**Tre schemi.**
- **salto-salto**: punto-punto di oggi, un salto dopo l'altro; ogni stazione riceve **tutto** prima di rimandarlo;
- **pipeline a turni**: i turni vengono dall'**orologio** con **riuso ogni 3 stazioni** (la stazione *i* parla negli slot con `slot mod 3 = i mod 3`); ogni stazione **rilancia subito** i pezzi sentiti (passa da RX a TX nello slot dopo), l'**ACK è implicito** (la *i* sente la *i+1* rilanciare il pezzo; l'ultima manda una mappa dei pezzi) e si rimanda il pezzo meno spedito fra quelli non confermati;
- **inondazione**: come la pipeline ma **senza conferme**, ogni stazione rilancia ogni pezzo 3 volte.

**Risultati.** Oggetto 5000 B, R9 (frame 2,2 s), 40 prove; tempo fino all'**ultima** stazione; il salto-salto negozia da solo il gradino di ogni salto (a 1,5 dB scende di gradino), la pipeline resta a R9. Il costo di avvio (HELLO e OFFER) di ogni salto è compreso.

| Stazioni | Margine fra vicine | Salto-salto | Pipeline a turni | Inondazione |
|---|---|---|---|---|
| 4 | 6 dB | 5 min | 3 min | 100 %, 7 min |
| 8 | 6 dB | 13 min | 3 min | 100 %, 7 min |
| 4 | 3 dB | 12 min | 4 min | 80 % |
| 8 | 3 dB | 29 min | **5 min** | 38 % |
| 8 | 1,5 dB (42 % di perdita) | 29 min | **9 min** | 0 % |

**Cosa mostra**
1. Il **tempo della pipeline cresce pochissimo con la lunghezza** (3-5 minuti da 4 a 8 stazioni a 3-6 dB), quello del salto-salto **cresce in modo lineare** (da 12 a 29 minuti): la **pipeline è da 3 a 6 volte più veloce** con 6-8 stazioni.
2. **Il riuso dei turni è il punto critico.** Con **F = 2** le vicine si sovrappongono sempre e **non si completa mai**; **F = 3** funziona; F = 4 e 5 completano ma più lentamente (6 e 8 minuti contro 5 a 8 stazioni, 3 dB). La cattura (da 3 a 15 dB) non cambia nulla perché la seconda è sempre 10,5 dB più debole.
3. **Senza conferme non si arriva:** l'inondazione completa solo con perdite quasi nulle; l'**ACK implicito** (ascoltare la vicina che rilancia) basta senza frame di ritorno dedicati.
4. Un oggetto da **20 kB** a 8 stazioni e 3 dB: circa **17 minuti** (budget di 10 minuti superato: serve la consegna parziale a livelli).

**Limiti.** Canale non calibrato, perdite indipendenti, stazioni a distanza uguale, turni dall'orologio perfetti (nessun errore di sincronismo), gradino fisso R9 per la pipeline, nessuna stazione che si sposta, nessun terminale nascosto oltre i due salti, il frame di conferma dell'ultima stazione costa uno slot, **mai provato su schede**. Il vantaggio di velocità dipende dall'orologio condiviso (NTP o GPS), come già deciso per i turni.

## 5. Piano
1. **Fatto:** gruppo in vista del mittente (slot, media ponderata); linea di stazioni (primo studio).
2. **Linea, secondo passo:** distanze irregolari e **buchi** (una stazione che salta), **errore di orologio** sui turni, stazione che si sposta, gradino della pipeline scelto dalla misura, e **consegna a livelli** per rispettare il budget.
3. **Terminali nascosti nel CQ di gruppo** (ricevitori che non si sentono fra loro).
4. **Stella con nodo ISO** che rilancia in broadcast e ricezione passiva; confronto con il caso senza nodo (la linea).
5. **Ingressi e uscite**, carosello, collisioni fra più CQ vicini.
6. Confronto finale e **scelta del protocollo CQ**; solo allora formato dei frame e firmware C++.
