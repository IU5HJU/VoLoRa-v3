# La fontana fra stazioni mobili e nodi isofrequenza: studio (30/11/2026)

> **Stato: studio sul PC, nessuna misura, nessuna prova su schede.** Il modello è a livello di frame con perdite indipendenti per ogni ricevitore (`tools/sim_fontana_mobili.py`, prove in `tests/sim/test_fontana_mobili.py`). Non simula collisioni, mobilità né il costo di calcolo sull'ESP32. Le conclusioni vanno lette per quello che sono: **indicazioni da confermare**, non decisioni.

## 1. La domanda
La rete reale sarà fatta soprattutto da **nodi isofrequenza** (ISO) e **stazioni mobili** ([voting-isofrequenza.md](voting-isofrequenza.md)). Il codice a fontana ([`tools/fontana.py`](../tools/fontana.py)) era stato deciso il 25/11/2026 solo per i **gruppi di ripetitori**. Conviene usarlo anche fra mobili e fra nodi e mobili?

## 2. Che cosa si confronta
Stesso oggetto (5000 B, simboli da 240 B a R6 e da 64 B a R10), stesso canale, **tempo = frame di dati + STATUS a slot di tutti i ricevitori**:
- **selettiva** (come oggi): finestre da 16 frame, si rimanda l'**unione** dei simboli mancanti;
- **fontana con ritorno**: prima i simboli sorgente (**sistematica**), poi giri di riparazione; ogni ricevitore dice di quanti simboli ha ancora bisogno e si manda il massimo; generazioni da 32 simboli (la decodifica è un'eliminazione di Gauss sui bit: su ESP32 non si può fare su migliaia di simboli);
- **carosello** (fontana **senza ritorno**): sorgente più una quota di riparazione, nessuno STATUS.

## 3. Risultati
**Un ricevitore (mobile-mobile punto-punto).** La fontana costa **da 3 a 27 % in più** (R6: 9 s contro 10 s con perdita 10 %, 12 s contro 14 s al 30 %): il codice casuale ha bisogno di qualche simbolo oltre K e il ritorno non serve. **Nessun vantaggio.**

**Più ricevitori (CQ di gruppo).** Con perdite diverse la selettiva rimanda l'unione dei mancanti, la fontana pochi simboli utili a tutti:

| Gradino e ricevitori | Selettiva | Fontana | Rapporto (tempo) | Frame selettiva / fontana |
|---|---|---|---|---|
| R6, 4 ricevitori 10-30 % | 18 s | 19 s | 1,07 | 38 / 33 |
| R6, 8 ricevitori 10-30 % | 26 s | 26 s | 1,01 | 46 / 35 |
| R10, 4 ricevitori 10-30 % | 8 min | 7 min | 0,89 | 142 / 120 |
| R10, 8 ricevitori 10-30 % | 11 min | 9 min | **0,80** | 174 / 126 |

A gradini **veloci** la fontana non guadagna niente (i frame costano poco, pesa il ritorno); a gradini **lenti** con **molti** ricevitori risparmia circa il 20 % del tempo e il 28 % dei frame. Con il **gruppo da 4** deciso il 30/11/2026 il vantaggio è piccolo (11 % a R10, nessuno a R6).

**Due trasmettitori non coordinati** (due nodi che si alternano verso 4 ricevitori, R10): selettiva con un trasmettitore 8 min / 141 frame; selettiva con **due che scelgono a caso** i mancanti 10 min / 174 frame (**doppioni**); fontana con due 7 min / 120 frame (gli ESI dei due non coincidono mai: nessun doppione e **nessuna coordinazione sul contenuto**).

**Carosello senza ritorno** (R6, 4 ricevitori 10-30 %): con il **10 %** di riparazione la riuscita è 0 %, con il **50 %** circa 52 %, con il **100 %** circa 97 %. Senza ritorno si paga con il **raddoppio dei frame** per avere la certezza.

## 4. Che cosa dice per la rete ISO più mobili
1. **Mobile-mobile diretto e gruppi piccoli: la fontana non serve.** La selettiva con STATUS è già vicina all'ottimo, ed è più semplice e adatta ai gradini.
2. **Dove la fontana ha davvero un vantaggio** sono i casi con **più trasmettitori non coordinati** o **ricevitori che non rispondono** (nodo che trasmette a tutte le mobili della sua zona, senza sapere chi ascolta; mobile in movimento che raccoglie simboli da **due nodi** a turno senza una sessione con ciascuno). Qui la selettiva ha bisogno di un ritorno verso ogni nodo e di sapere cosa ha già mandato l'altro.
3. **La sistematica è importante:** i primi K simboli sono i pezzi veri. Una stazione **senza decodificatore** li riceve come pezzi normali; solo la riparazione richiede il codice. Si può introdurre la fontana **per gradi**, senza rompere chi non la capisce.
4. **Il carosello costa tempo in aria:** vale solo dove il canale è del nodo e nessun altro deve parlare (isofrequenza con turni), non fra mobili.

## 5. Costi da mettere in conto (non misurati)
- **Calcolo:** eliminazione di Gauss su generazioni da 32 simboli è piccola (matrice di 32 × 32 bit), ma **su ESP32 non è misurata**; generazioni più grandi costano di più.
- **Memoria:** i simboli ricevuti si tengono finché la generazione non decodifica; con oggetti fino a 64 kB il progetto ha già la RAM della T3 e la microSD.
- **Formato:** il DATA porta un offset di pezzo, non un ESI; serve un **frame nuovo** (probabilmente un sottotipo del frame 14, 1-63 mesh) che porta generazione, ESI e simbolo.
- **Adattamento:** con la fontana si perde la mappa dei pezzi dello STATUS: il gradino si adatta solo dalla perdita complessiva.

## 6. Raccomandazione (confermata dall'autore il 30/11/2026)
- **Non** usare la fontana fra mobili in punto-punto né nel gruppo da 4 (resta la selettiva).
- **Riservarla** al lato nodo: trasmissione dei **nodi ISO verso le mobili** (più nodi che servono la stessa zona, mobile in movimento fra due coperture) e ai gruppi di ripetitori già previsti, **sistematica** e per **generazioni**.
- **Prossimo lavoro (deciso il 30/11/2026)**: costruire il modello che manca: **mobile in movimento** che passa fra due nodi isofrequenza, con perdite che cambiano nel tempo e tempi di arrivo diversi, e misurare il costo di Gauss sull'ESP32.

## 7. Limiti dello studio
Perdite **indipendenti** (nessuna correlazione tra ricevitori o nel tempo), nessuna collisione degli STATUS, nessuna mobilità, un solo oggetto da 5000 B, ritorno senza perdite; i numeri vengono da 40 prove per caso (carosello 200). Il costo di calcolo sull'ESP32 non è stato misurato.

## 8. La mobile in movimento fra due nodi ISO (simulatore `tools/sim_mobile_iso.py`, 30/11/2026)
**Modello.** Due nodi isofrequenza a 60 km con lo stesso oggetto (5000 B); la mobile parte a caso nella zona debole fra i due e percorre 10-40 km a 50 o 100 km/h; perdita logaritmica (n = 3,5, 100 dB a 1 km), ombreggiamento lento indipendente per nodo (σ 6 dB, 20 s), affievolimento veloce, gradino fisso (R10 o R11). 200 percorsi per caso.
- **selettiva:** sessione con il nodo che si sente meglio (voto dei nodi), finestre da 16 frame con STATUS, se il collegamento cade la mobile rifà l'incontro con il nodo migliore e manda la sua mappa dei pezzi;
- **fontana a turni:** i due nodi trasmettono simboli (ESI pari e dispari) a turno dall'orologio, senza sessione e senza ritorno;
- **fontana a nodi liberi:** i due nodi trasmettono sempre; dove la mobile ne sente uno riceve tutto il suo flusso, dove ne sente due simili i frame si sovrappongono (cattura a 6 dB).

| Gradino e percorso | Selettiva: arriva / tempo | Fontana a turni | Fontana a nodi liberi |
|---|---|---|---|
| R10, 10 km a 50 km/h | 100 % / 5 min | 100 % / 8 min | 94 % / 8 min |
| R10, 20 km a 100 km/h | 100 % / 5 min | 100 % / 8 min | 100 % / 8 min |
| R11, 10 km a 50 km/h | 47 % / 11 min | 2 % | 2 % |
| R11, 20 km a 50 km/h | 100 % / 13 min | 100 % / 15 min | 98 % / 19 min |
| R11, 20 km a 100 km/h | 24 % / 12 min | 0 % | 0 % |

**Cosa mostra: l'ipotesi non è confermata.** Con **una sola mobile** la selettiva è **più veloce** (5 minuti contro 8 a R10) e **arriva più spesso** (a R11 su 10 km 47 % contro 2 %). Le ragioni: (1) il nodo che serve la mobile le dà **tutta** la capacità del canale, mentre il carosello a turni ne dà **metà** (l'altro turno è del nodo che la mobile non sente); (2) con i nodi liberi, nella zona in cui i due livelli sono simili **i frame si sovrappongono**; (3) la selettiva, con il voto dei nodi, **non soffre il passaggio da un nodo all'altro**: nel modello rifà l'incontro in media 1,3-1,8 volte e ne esce comunque. **Costo del cambio di nodo non trascurabile ma piccolo.**

**Dove il carosello resta vantaggioso (calcolo, non simulato).** Con **più mobili nella stessa zona** il carosello serve **tutte insieme** con lo stesso tempo (8 minuti a R10), mentre la selettiva le serve **una dopo l'altra** (4 mobili: circa 20 minuti) o in gruppo da 4, che però vale dentro la copertura di **un** nodo. E vale quando **non si sa chi ascolta** (annunci a tutti, bollettini): nessun incontro, nessuna sessione. Il prezzo è il raddoppio del tempo in aria per la certezza (par. 3) e il canale occupato in continuazione dai nodi.

**Limiti.** Gradino fisso (nessuna salita né discesa), perdite non calibrate, nessuna collisione fra mobili, i turni dell'orologio ipotizzati perfetti, un solo oggetto da 5000 B.

## 9. Conclusione aggiornata
La raccomandazione del par. 6 **resta**, con una correzione: la fontana **non** conviene per servire **una** mobile in movimento fra due nodi (la selettiva con voto dei nodi è migliore). Il suo posto è il **broadcast a molte mobili o a ricevitori ignoti** (bollettini, annunci, oggetti per tutta la zona) e i **ripetitori non coordinati**. Si decide se costruire quel caso (più mobili in una zona, ingressi in momenti diversi) prima di scrivere il formato del frame a fontana.
