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
