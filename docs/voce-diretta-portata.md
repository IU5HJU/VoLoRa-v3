# Voce diretta fra due mobili: quanta portata si guadagna cambiando modo

> **Nota del 08/12/2026 — la voce V2 è abbandonata nel firmware V3.** Il «Modo Standard» di questo studio (la voce V2 a 3200 con lo shift dei ripetitori) non c'è più: la **voce standard V3** è la stessa sessione della voce diretta **bloccata** a 3200 su R5 (nessuna negoziazione), e fra le due voci il mobile passa subito, senza riavvio. Vedi [voce-standard-v3.md](voce-standard-v3.md) (voce standard, voce diretta, ripetitore del nodo). La voce V2 costava circa 168 kB di RAM, troppi per la T3 e la T-Beam: vedi [voce-standard-v3.md](voce-standard-v3.md).


**Stato (03/12/2026):** **idea e simulazione**, nessun codice nel firmware. Il simulatore (`tools/sim_voce_portata.py`, prova `tests/sim/test_voce_portata.py`) usa il modello di canale del progetto con una perdita di percorso: i **rapporti** fra modi sono informativi, le **distanze assolute no** (nessuna misura su schede, calibrazione assunta). La qualità del parlato dei modi lenti **non è simulata**.

## 1. Il perimetro deciso (03/12/2026)
- Il cambio di modo della voce serve alla **comunicazione diretta in isofrequenza fra due stazioni mobili**.
- **Verso nodi e ripetitori resta la voce standard** (voce a 3200 su SF7/BW250, invariata). Un nodo non traduce niente e non ascolta modi lenti.
- Di base la voce fra due mobili resta la voce standard a 3200: chi è in voce standard vicino sente come sempre. Il modo lento è un'**aggiunta fra due mobili V3**, solo con tre condizioni: sono due, entrambe V3, e il collegamento lo richiede.

## 2. La voce in tempo reale non ha ritrasmissione
Un pacchetto perso è un buco della durata del pacchetto. Quindi non basta che un gradino sia «abbastanza veloce»: la voce di un pacchetto deve stare in aria in meno tempo di quanto dura, **compresi preambolo e intestazione** (12 byte come la voce standard). Rifatti i conti con pacchetti veri (`occupazione` = tempo in aria / durata della voce):

| Modo | Pacchetto | Occupazione | Latenza minima | Note |
|---|---|---|---|---|
| 3200 a R5 (voce standard) | 0,48 s, 204 B | 34 % | 0,64 s | riferimento |
| 3200 a R6 | 0,48 s | 60 % | 0,77 s | |
| 1200 a R7 | 0,48 s, 84 B | 49 % | 0,72 s | |
| 1200 a R8 | 1 s, 162 B | 84 % | 1,84 s | con 0,5 s: 98 %, non sostenibile |
| 700C a R8 | 0,48 s, 54 B | 73 % | 0,83 s | |
| 700C a R8 | 1 s, 99 B | 55 % | 1,55 s | |
| 450 a R9 | 1 s, 68 B | 74 % | 1,74 s | con 0,5 s: 103 %, non sostenibile |
| 450 a R9 | 2 s, 124 B | 59 % | 3,19 s | |

- **Il limite per la voce è R9** (con il 450 e pacchetti da 1-2 s). **Da R10 in giù la voce in tempo reale non è possibile**: a R10 anche il 450 occupa il 238-411 % del tempo.
- **Correzione:** avevo detto che il 700C su R9 e il 450 su R9 occupavano il 46-54 %. Era sbagliato: usavo la velocità utile del gradino per le immagini e non il costo del preambolo di un pacchetto corto.

## 3. Portata, rispetto alla voce standard (perdita di pacchetti 10 %)
Gradino per gradino, il guadagno in portata dipende dall'esponente di perdita `n` (2,0 visibilità, 2,7 periferia, 3,5 urbano):

| Modo | n = 2,0 | n = 2,7 | n = 3,5 | Occupazione |
|---|---|---|---|---|
| 3200 a R5 (voce standard) | x1,00 | x1,00 | x1,00 | 34 % |
| 3200 a R6 | x1,33 | x1,24 | x1,18 | 60 % |
| 1200 a R7 | x1,94 | x1,64 | x1,46 | 49 % |
| 1200 a R8, pacchetti da 1 s | x2,57 | x2,01 | x1,72 | 84 % |
| 700C a R8 | x2,88 | x2,19 | x1,83 | 73 % |
| 700C a R8, pacchetti da 1 s | x2,70 | x2,09 | x1,77 | 55 % |
| 450 a R9, pacchetti da 1 s | x3,75 | **x2,66** | x2,13 | 74 % |
| 450 a R9, pacchetti da 2 s | x3,52 | x2,54 | x2,05 | 59 % |

Lettura: il 700C a R8 più che raddoppia la portata (**x1,8-2,9**), il 450 a R9 arriva a **x2,1-3,7**, ma con una latenza di 2-3 s e una qualità del parlato che non è stata valutata. Il 3200 a R6 guadagna solo il 20-30 % e occupa il 60 % del canale: **poco conveniente**.

## 4. Copertura dei luoghi (ombra 6 dB, n = 2,7, perdita entro il 20 %)
A distanza = multipli della portata voce standard:

| Modo | 0,5x | 1x | 1,5x | 2x | 3x |
|---|---|---|---|---|---|
| 3200 a R5 (voce standard) | 91 % | 52 % | 24 % | 14 % | 2 % |
| 700C a R8 | 100 % | 94 % | 81 % | 63 % | 31 % |
| 450 a R9, 1 s | 100 % | 97 % | 89 % | 75 % | 42 % |

Alla portata della voce standard il modo lento copre quasi tutti i luoghi (94-97 % invece del 52 %); a 1,5 volte la portata ne copre ancora 81-89 % contro il 24 %.

## 5. Come potrebbe funzionare
1. **Sessione «voce diretta»:** riuso della negoziazione già scritta per le immagini (HELLO, PROBE, MODE-SET a R10): una volta per QSO, 10-20 s; il tipo di sessione sarebbe nuovo.
2. **Cambio di modo fra un over e l'altro:** si decide a ogni turno; il **rapporto di ricezione** («ti ho sentito a X dB, perdita Y») viaggia **nell'intestazione dell'over successivo**, senza frame in più.
3. **Ritorno alla voce standard** se il collegamento si interrompe o dopo un tempo senza risposta (come per le immagini).
4. **Solo due stazioni:** a tre o più si resta in voce standard.
5. **Chiamata:** per scoprire se l'altro è V3 a un gradino che non sta ascoltando serve un orologio comune (beacon: [coordinamento-orario.md](coordinamento-orario.md)) o un accordo a voce con una **voce di menu** su entrambe le mobili: la versione più semplice.

## 6. Cosa non c'è e non si sa
- **Nessuna misura su schede**: sensibilità e velocità sono calcolate; il modello di canale non è validato per la voce.
- **Qualità del parlato** del 700C e del 450 e la loro comprensibilità in presenza di buchi.
- **Una radio sola:** durante la sessione diretta la mobile non ascolta la voce standard.
- **Coesistenza**: i modi lenti occupano più a lungo il canale e le mobili in voce standard non li vedono con il CAD (da misurare).
- **Latenza** e comportamento della conversazione con 1-3 s per frase.
- Formato dei pacchetti di voce e del rapporto nell'intestazione: da definire con domande.

## 7. Decisioni sul formato (03/12/2026, domande a scelta multipla)
| Punto | Scelta |
|---|---|
| **Avvio** | **accordo a voce e voce di menu «Lunga portata»** su entrambe le mobili; poi HELLO, PROBE e MODE-SET a R10 (10-20 s) e scelta del modo. Niente scoperta automatica e niente orologio comune per ora |
| **Scala dei modi** | **fino a R8 con il 700C**: 3200 a R5 (la voce standard), 1200 a R7, 700C a R8, pacchetti da 0,5 s (occupazione 34-73 %, latenza sotto 1 s, portata x1,8-2,9). Il 450 a R9 resta fuori da questa versione |
| **Rapporto nell'intestazione** | nel primo pacchetto di ogni over: **RSSI, SNR, perdita % dei pacchetti dell'over precedente e modo proposto** per il prossimo (circa 5 byte). Nominativo e **posizione** viaggiano sempre, come nel START della voce standard |
| **Canale** | **stessa frequenza della voce standard, altri parametri** (SF e banda del gradino): le voce standard vicine non decodificano e il loro CAD non vede queste trasmissioni, rischio di collisione da misurare (P8) |
| **Direzioni** | **ciascuna mobile sceglie il proprio modo**, quello che l'altra le ha proposto: antenne e potenze diverse possono dare modi diversi nei due versi |
| **Partenza** | dal modo scelto con le PROBE (il più veloce che regge con 6 dB di margine), poi si aggiusta a ogni over; **3 PROBE** nella negoziazione (circa 13 s) |
| **Ritorno alla voce standard** | **solo a comando dell'operatore** («Esci»): nessun timer |

**Attenzione al ritorno solo manuale:** se l'altra mobile sparisce, la nostra resta sul modo lento e **non ascolta la voce standard** finché l'operatore non preme «Esci». È una conseguenza di questa scelta (non c'è un timer): il display dovrebbe segnalare in modo ben visibile «voce diretta attiva, voce standard non in ascolto» e il tempo dall'ultima ricezione. Da riconsiderare se in prova dà problemi.

**Da definire ancora:** il frame di voce (tipo, intestazione, numero di sequenza), la durata del pacchetto per modo, il riuso di HELLO/PROBE/MODE-SET come sessione di tipo «voce diretta», la soglia di salita e discesa (di partenza quelle delle immagini: 6 dB e 3 dB), la voce di menu e la schermata, e il codec 700C/1200 nel firmware (oggi non c'è nessun codec).

## 8. Formato e negoziazione (decisioni e riferimento del 03/12/2026)
**Frame VOCE (mesh 14/13)**, scelto come sottotipo mesh (come TESTO e HAVE):

| Campo | Byte | Note |
|---|---|---|
| intestazione | 2 | `0x3E 0x0D` |
| flag | 1 | bit 0 **START**, bit 1 **ultimo pacchetto**, bit 2-4 **modo** (0 = 3200 a R5, 1 = 1200 a R7, 2 = 700C a R8), bit 5-7 a zero |
| sequenza | 1 | 8 bit, 0 nel primo pacchetto di ogni over |
| solo con START | 18 | nominativo (6), **posizione** (7), rapporto di ricezione dell'over precedente (5: RSSI, SNR, perdita %, modo proposto, pacchetti sentiti) |
| audio | 192 / 72 / 42 | un pacchetto da 0,48 s: 3200 (12 frame da 40 ms), 1200, 700C |

Frame di 196, 76 e 46 byte (più 18 con START): in aria 0,16, 0,23 e 0,31 s, cioè **occupazione 33, 47 e 64 %**. L'intestazione è più corta dei 12 byte che avevo ipotizzato.

**Regole del modo** (`tools/voce_diretta.py`): si sceglie il modo di qualità migliore che regge con **6 dB di margine** (il più robusto basta con 3 dB, sotto non c'è collegamento); chi ascolta propone un modo **più robusto** se la perdita dell'over supera il **20 %** e uno **più veloce** dopo **2 over con perdita sotto il 2 %** se il margine regge; la proposta viaggia nel primo pacchetto dell'over successivo e si applica all'over dopo.

**Tempi della negoziazione a R10** (dal simulatore, mediana di 30 prove): **6,2 s** se la misura è quella che la risposta all'HELLO porta già (RSSI e SNR, senza PROBE), **13,4 s** con 3 PROBE, **23,2 s** con 8 PROBE come le immagini; con un collegamento al limite i ritentativi dell'HELLO (ogni 5 s) aggiungono 10 s. **Scelta del 03/12/2026: 3 PROBE**, circa 13 s a R10 (con un collegamento al limite fino a 23 s per i ritentativi). Il «10/20 secondi» è quindi 13 s di norma.

**Conversazione simulata** (24 over, portata voce standard assunta di 2 km a n = 2,7): over usabili con la voce standard fissa e con il modo adattivo: a 0,6x 100 % e 100 %; a 1,0x 83 % e 100 %; a **1,4x 0 % e 100 %**; a 1,8x 0 % e 99 %; a 2,2x 0 % e 84 %. Da vicino resta il 3200; il modo non ondeggia (al massimo 6 cambi in 24 over, in media meno di 3).

## 9. Lo schermo durante l'attesa e la conversazione
Scelte (03/12/2026): il **tempo che scorre** con le fasi, il **nominativo che appare** a caratteri grandi appena il corrispondente risponde; in conversazione nominativo, modo dei due versi, barre e perdita; **nessuna risposta dopo 25 s** e ritorno alla voce standard; **chiamata a un nominativo scelto**, quindi più risposte non sono un problema (l'HELLO porta il destinatario e rispondono solo quelle chiamate). Modello provato sul PC (`firmware/v3/src/display_model.h`, `tests/test_display.cpp`, 105 controlli), **mai visto su un OLED vero**:

```
Chiamata                    Trovato                     In conversazione            Nessuna risposta
| IU5HJU 433.475MHz     |D  | IU5HJU 433.475MHz     |D  | IU5HJU 433.475MHz     |D  | IU5HJU 433.475MHz     |D
| CERCO...    (grande)  |   | IK5XYZ      (grande)  |   | IK5XYZ      (grande)  |   | NESSUNA     (grande)  |
| Chiamo IK5XYZ         |   | JN53nm 2.1km          |   | TX700C RX1200         |   | risposta da IK5XYZ    |
| [barra 50 %]          |   | [barra 70 %]          |   | Perd 4%  Liv ####     |   | Torno in ascolto      |
| 7 s                   |   | 9s ###.               |   | DIR 03:25             |   | Vol 7/10              |
```
- **D** in alto a destra segna la voce diretta (nuovo glifo); **la riga in alto è quella dei Dati, «CALL 433.475MHz»** (richiesta dell'autore, 08/12/2026), non più il titolo «VOCE DIRETTA». La **riga in alto è sempre «CALL freq»** con la lettera del modo (08/12/2026): **D** nel modo Dati e nella voce diretta, **S** nella voce standard (sessione bloccata), che inoltre ha la riga in basso porta «STD» invece della durata e a riposo si legge «Premi PTT per parlare» e l'ultima stazione sentita. Dopo 10 s senza pacchetti la riga dice «Nessun segnale 12s».
- La barra della chiamata arriva al massimo al 95 % finché il corrispondente non risponde; da lì la barra segue le fasi: trovato 30 %, **misura 3 PROBE da 30 a 80 %** (un terzo ciascuna), scelta 90 %.
- Le **barre del segnale** vengono dal margine in dB (sotto 3 una, sotto 6 due, sotto 10 tre, oltre quattro).
- **Più corrispondenti:** con la chiamata a un nominativo la questione non si pone nella chiamata; **in una conversazione a due** gli altri V3 che sentono sono ignorati. Resta da decidere cosa far vedere se un'altra mobile V3 prova a chiamare mentre siamo in voce diretta (oggi: niente, la voce standard è sorda).
- Da fare ancora: la voce di menu «Lunga portata» per scegliere il corrispondente (lista delle ultime stazioni sentite), le transizioni di schermo dal firmware e un modo per far sentire l'attesa (tono o vibrazione, se la scheda ha un buzzer).


## 10. Modo S, alta qualità e 2,4 GHz (estensione del 03/12/2026)
**Stato:** riferimento Python (`tools/voce_diretta.py`, prova `tests/sim/test_voce_diretta.py`) e **voce di menu con sottomenu** nel firmware (`menu.h`, `main_mobile.cpp`, prova `test_menu`, `test_display`). **Nessun codec, nessuna voce nel firmware, nessuna misura su schede.** Le portate sono quelle del modello assunto (voce standard a 2 km con n = 2,7), quindi **rapporti informativi, distanze no**.

**Richiesta dell'autore:** un modo diretto in voce standard (**modo S**) per quando tutti i corrispondenti sono in ottima portata; voce estesa fino a R0 e al 2,4 GHz; due o più stazioni che si sentono bene devono poter usare il massimo delle risorse. **Decisioni:** le risorse vanno in **più qualità** (non più robustezza); il codec sopra Codec2 è **G.711 a 64 kbit/s**; menu con **una voce «Voce diretta»** e sottoscelta; **2,4 GHz nella scala ma spento fino alle misure**.

### Il menu (decisioni del 03/12/2026, corrette e completate lo stesso giorno)
Il **modo S** (la **voce standard**, 3200 a R5, stessa frequenza, nessuna negoziazione) è la modalità «Standard» del menu. **«Voce diretta»** ha **tre sottomenu**: **Diretta standard** (la voce standard su frequenza comune, per tutti i partecipanti di un QSO a breve distanza: l'unico modo sicuro, provato sul campo), **Alte prestazioni** e **Alta qualità** (per comunicazioni punto-punto ad alte prestazioni, a lunga distanza o a cortissima distanza). **Nessun riavvio** per cambiare modo: la scala R14-R0 e il 2,4 GHz lo permettono a caldo.

| Voce | Modi usati | Negoziazione |
|---|---|---|
| **Modo Standard** (menu principale) | solo 3200 a R5 (la voce voce standard, con lo shift dei ripetitori) | **nessuna**: è la voce standard |
| **Voce diretta → Diretta standard** | 3200 a R5, **frequenza comune**, simplex | nessuna: è la voce standard |
| **Voce diretta → Alte prestazioni** | 3200 a R5, 1200 a R7, 700C a R8 | a R10 (HELLO, 3 PROBE, MODE-SET) come da §8 |
| **Voce diretta → Alta qualità** | **G.711 a R0**, **G.711 a R1**, poi i tre modi Codec2 | come sopra; si parte dal modo migliore che regge con 6 dB |
| (2,4 GHz) | nella scala dei modi, **non nel menu**, spento | modulo Ebyte E28 su seriale: latenza, buffer e capacità non noti |

**Studio futuro:** protocollo standard con G.711 per i **nodi casalinghi a cortissima distanza** e **reflector con transcodifica** Codec2 ↔ G.711; il punto fermo resta la compatibilità con le infrastrutture V2.

### I due modi G.711
G.711 a 64 kbit/s sono 8 byte per millisecondo: 0,48 s di audio sarebbero 3840 byte, oltre i 255 di un frame. Quindi **un frame VOCE ogni 28 ms con 224 byte di audio** (frame di 228 byte, 246 con START). Il campo modo del frame (3 bit) porta i nuovi valori **3 = G.711 a R1** e **4 = G.711 a R0**; la sequenza a 8 bit gira ogni 7,2 s (un over dura al massimo 8 s: il ricevitore ordina per arrivo).

| Modo | Frame | In aria | Occupazione | Sensibilità | Livello per 6 dB | Portata (assunta) |
|---|---|---|---|---|---|---|
| 3200 a R5 (**S**) | 196 B | 0,156 s ogni 0,48 s | 33 % | -121,5 dBm | -115,5 dBm | circa 1,6 km |
| 1200 a R7 | 76 B | 0,226 s | 47 % | -126,5 dBm | -120,5 dBm | circa 2,5 km |
| 700C a R8 | 46 B | 0,308 s | 64 % | -129,5 dBm | -123,5 dBm | circa 3,2 km |
| **G.711 a R1** | 228 B | 19 ms ogni 28 ms | **68 %** | -103,0 dBm | -97,0 dBm | circa 330 m |
| **G.711 a R0** | 228 B | 13 ms ogni 28 ms | **45 %** | -102,0 dBm | -96,0 dBm | circa 310 m |

**Il prezzo:** i modi veloci hanno sensibilità peggiore di quasi **20 dB**, cioè una portata circa **5 volte minore**. L'alta qualità vale **solo per collegamenti ottimi** (qualche centinaio di metri nel modello). Fuori scende da sola ai modi Codec2, come la lunga portata; chi vuole la portata massima sceglie «Lunga portata». Nelle prove (24 over): a 200 m resta su G.711 a R0 senza perdite; a 1 km è già sui modi Codec2 e regge.

### Due o più stazioni
Sulla stessa frequenza si parla a turno (mezzo duplex): **un solo modo per tutte**, deciso dalla **più debole** (`group_mode`: il modo che regge al livello minimo, con 6 dB). Il modo S non ha nulla da decidere: è la voce standard. Con più corrispondenti il passaggio all'alta qualità richiede che **tutti** si sentano ben sopra -96 dBm; basta una stazione più lontana e il gruppo resta su Codec2.

### Cosa manca
- Il **codec G.711** (A-law o µ-law, da scegliere) e la riproduzione: oggi nel firmware non c'è nessuna voce.
- La **misura reale** dell'occupazione (commutazione TX/RX a 28 ms e 68 % di occupazione a R1 sono al limite per mezzi non pensati per questo) e della sensibilità FSK: le cifre vengono dalla scala dei modi, calcolate.
- Il **2,4 GHz**: da misurare con il modulo reale (piano di prova da definire).
- Lunga portata e alta qualità nel sottomenu sono mostrate «(presto)»: oggi si può solo tornare indietro.

## 11. Realizzazione (05/12/2026)
La voce diretta V3 a scalini è il **secondo modo di voce** del firmware (Voce diretta, accanto a Voce standard; Dati V3 è il terzo modo), con riavvio solo per i Dati: [voce-standard-v3.md](voce-standard-v3.md). Scritta e provata sul PC, mai su schede. **Scostamento dalle decisioni del §7: un solo modo per tutta la sessione, uguale nei due versi** (non uno per direzione) e senza adattamento fra gli over, in attesa di una scelta dell'autore sul modo di non perdere l'allineamento.
