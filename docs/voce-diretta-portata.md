# Voce diretta fra due mobili: quanta portata si guadagna cambiando modo

**Stato (03/12/2026):** **idea e simulazione**, nessun codice nel firmware. Il simulatore (`tools/sim_voce_portata.py`, prova `tests/sim/test_voce_portata.py`) usa il modello di canale del progetto con una perdita di percorso: i **rapporti** fra modi sono informativi, le **distanze assolute no** (nessuna misura su schede, calibrazione assunta). La qualità del parlato dei modi lenti **non è simulata**.

## 1. Il perimetro deciso (03/12/2026)
- Il cambio di modo della voce serve alla **comunicazione diretta in isofrequenza fra due stazioni mobili**.
- **Verso nodi e ripetitori resta tutto V2** (voce a 3200 su SF7/BW250, invariata). Un nodo non traduce niente e non ascolta modi lenti.
- Di base la voce fra due mobili resta la V2 a 3200: chi ha una V2 vicina sente come sempre. Il modo lento è un'**aggiunta fra due mobili V3**, solo con tre condizioni: sono due, entrambe V3, e il collegamento lo richiede.

## 2. La voce in tempo reale non ha ritrasmissione
Un pacchetto perso è un buco della durata del pacchetto. Quindi non basta che un gradino sia «abbastanza veloce»: la voce di un pacchetto deve stare in aria in meno tempo di quanto dura, **compresi preambolo e intestazione** (12 byte come la V2). Rifatti i conti con pacchetti veri (`occupazione` = tempo in aria / durata della voce):

| Modo | Pacchetto | Occupazione | Latenza minima | Note |
|---|---|---|---|---|
| 3200 a R5 (V2 Standard) | 0,48 s, 204 B | 34 % | 0,64 s | riferimento |
| 3200 a R6 | 0,48 s | 60 % | 0,77 s | |
| 1200 a R7 | 0,48 s, 84 B | 49 % | 0,72 s | |
| 1200 a R8 | 1 s, 162 B | 84 % | 1,84 s | con 0,5 s: 98 %, non sostenibile |
| 700C a R8 | 0,48 s, 54 B | 73 % | 0,83 s | |
| 700C a R8 | 1 s, 99 B | 55 % | 1,55 s | |
| 450 a R9 | 1 s, 68 B | 74 % | 1,74 s | con 0,5 s: 103 %, non sostenibile |
| 450 a R9 | 2 s, 124 B | 59 % | 3,19 s | |

- **Il limite per la voce è R9** (con il 450 e pacchetti da 1-2 s). **Da R10 in giù la voce in tempo reale non è possibile**: a R10 anche il 450 occupa il 238-411 % del tempo.
- **Correzione:** avevo detto che il 700C su R9 e il 450 su R9 occupavano il 46-54 %. Era sbagliato: usavo la velocità utile del gradino per le immagini e non il costo del preambolo di un pacchetto corto.

## 3. Portata, rispetto alla V2 (perdita di pacchetti 10 %)
Gradino per gradino, il guadagno in portata dipende dall'esponente di perdita `n` (2,0 visibilità, 2,7 periferia, 3,5 urbano):

| Modo | n = 2,0 | n = 2,7 | n = 3,5 | Occupazione |
|---|---|---|---|---|
| 3200 a R5 (V2) | x1,00 | x1,00 | x1,00 | 34 % |
| 3200 a R6 | x1,33 | x1,24 | x1,18 | 60 % |
| 1200 a R7 | x1,94 | x1,64 | x1,46 | 49 % |
| 1200 a R8, pacchetti da 1 s | x2,57 | x2,01 | x1,72 | 84 % |
| 700C a R8 | x2,88 | x2,19 | x1,83 | 73 % |
| 700C a R8, pacchetti da 1 s | x2,70 | x2,09 | x1,77 | 55 % |
| 450 a R9, pacchetti da 1 s | x3,75 | **x2,66** | x2,13 | 74 % |
| 450 a R9, pacchetti da 2 s | x3,52 | x2,54 | x2,05 | 59 % |

Lettura: il 700C a R8 più che raddoppia la portata (**x1,8-2,9**), il 450 a R9 arriva a **x2,1-3,7**, ma con una latenza di 2-3 s e una qualità del parlato che non è stata valutata. Il 3200 a R6 guadagna solo il 20-30 % e occupa il 60 % del canale: **poco conveniente**.

## 4. Copertura dei luoghi (ombra 6 dB, n = 2,7, perdita entro il 20 %)
A distanza = multipli della portata V2:

| Modo | 0,5x | 1x | 1,5x | 2x | 3x |
|---|---|---|---|---|---|
| 3200 a R5 (V2) | 91 % | 52 % | 24 % | 14 % | 2 % |
| 700C a R8 | 100 % | 94 % | 81 % | 63 % | 31 % |
| 450 a R9, 1 s | 100 % | 97 % | 89 % | 75 % | 42 % |

Alla portata della V2 il modo lento copre quasi tutti i luoghi (94-97 % invece del 52 %); a 1,5 volte la portata ne copre ancora 81-89 % contro il 24 %.

## 5. Come potrebbe funzionare
1. **Sessione «voce diretta»:** riuso della negoziazione già scritta per le immagini (HELLO, PROBE, MODE-SET a R10): una volta per QSO, 10-20 s; il tipo di sessione sarebbe nuovo.
2. **Cambio di modo fra un over e l'altro:** si decide a ogni turno; il **rapporto di ricezione** («ti ho sentito a X dB, perdita Y») viaggia **nell'intestazione dell'over successivo**, senza frame in più.
3. **Ritorno alla V2** se il collegamento si interrompe o dopo un tempo senza risposta (come per le immagini).
4. **Solo due stazioni:** a tre o più si resta in V2.
5. **Chiamata:** per scoprire se l'altro è V3 a un gradino che non sta ascoltando serve un orologio comune (beacon: [coordinamento-orario.md](coordinamento-orario.md)) o un accordo a voce con una **voce di menu** su entrambe le mobili: la versione più semplice.

## 6. Cosa non c'è e non si sa
- **Nessuna misura su schede**: sensibilità e velocità sono calcolate; il modello di canale non è validato per la voce.
- **Qualità del parlato** del 700C e del 450 e la loro comprensibilità in presenza di buchi.
- **Una radio sola:** durante la sessione diretta la mobile non ascolta la V2.
- **Coesistenza**: i modi lenti occupano più a lungo il canale e le V2 non li vedono con il CAD (piano di prova P8 in [piano-prove-schede-v3.md](piano-prove-schede-v3.md)).
- **Latenza** e comportamento della conversazione con 1-3 s per frase.
- Formato dei pacchetti di voce e del rapporto nell'intestazione: da definire con domande.

## 7. Decisioni sul formato (03/12/2026, domande a scelta multipla)
| Punto | Scelta |
|---|---|
| **Avvio** | **accordo a voce e voce di menu «Lunga portata»** su entrambe le mobili; poi HELLO, PROBE e MODE-SET a R10 (10-20 s) e scelta del modo. Niente scoperta automatica e niente orologio comune per ora |
| **Scala dei modi** | **fino a R8 con il 700C**: 3200 a R5 (la V2), 1200 a R7, 700C a R8, pacchetti da 0,5 s (occupazione 34-73 %, latenza sotto 1 s, portata x1,8-2,9). Il 450 a R9 resta fuori da questa versione |
| **Rapporto nell'intestazione** | nel primo pacchetto di ogni over: **RSSI, SNR, perdita % dei pacchetti dell'over precedente e modo proposto** per il prossimo (circa 5 byte). Nominativo e **posizione** viaggiano sempre, come nel START della V2 |
| **Canale** | **stessa frequenza della V2, altri parametri** (SF e banda del gradino): le V2 vicine non decodificano e il loro CAD non vede queste trasmissioni, rischio di collisione da misurare (P8) |
| **Direzioni** | **ciascuna mobile sceglie il proprio modo**, quello che l'altra le ha proposto: antenne e potenze diverse possono dare modi diversi nei due versi |
| **Partenza** | dal modo scelto con le PROBE (il più veloce che regge con 6 dB di margine), poi si aggiusta a ogni over |
| **Ritorno alla V2** | **solo a comando dell'operatore** («Esci»): nessun timer |

**Attenzione al ritorno solo manuale:** se l'altra mobile sparisce, la nostra resta sul modo lento e **non ascolta la V2** finché l'operatore non preme «Esci». È una conseguenza di questa scelta (non c'è un timer): il display dovrebbe segnalare in modo ben visibile «voce diretta attiva, V2 non in ascolto» e il tempo dall'ultima ricezione. Da riconsiderare se in prova dà problemi.

**Da definire ancora:** il frame di voce (tipo, intestazione, numero di sequenza), la durata del pacchetto per modo, il riuso di HELLO/PROBE/MODE-SET come sessione di tipo «voce diretta», la soglia di salita e discesa (di partenza quelle delle immagini: 6 dB e 3 dB), la voce di menu e la schermata, e il codec 700C/1200 nel firmware (oggi non c'è nessun codec).

