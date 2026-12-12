# Il coordinamento dell'orario con i beacon

**Stato (02/12/2026):** il sistema è **scritto e provato sul PC** (riferimento Python, firmware C++ con vettori, simulatore a più salti, prova con Station vere). **Non è mai stato eseguito su una scheda**: i valori dei termini di incertezza (10 ms per salto, 20 ppm di deriva, 5 ms del PPS) sono ipotesi di lavoro da misurare.

Idea dell'autore (02/12/2026): le periferiche sul campo non hanno bisogno di un GPS, di un telefono o di Internet per sapere che ora è. **Si passano l'ora l'una con l'altra**, dentro i beacon e le trasmissioni che già fanno, e ognuna dichiara quanto è sicura dell'ora che ha. Basta che una sola stazione della zona abbia un'ora buona (un GPS con PPS, un telefono collegato, un nodo con NTP) perché l'ora si propaghi a tutte le altre, con un'incertezza che cresce a ogni salto e che resta **sempre dichiarata**.

## 1. Perché serve l'ora
Le funzioni **a turni** del V3 non usano frame di sincronizzazione: ogni stazione ricava dall'**ora UTC** quando tocca a lei.
- Il **GRUPPO** dei ripetitori porta `start_utc`, la guardia e l'elenco; da qui nascono gli slot del **ping-pong** ([allineamento-mesh.md](allineamento-mesh.md)).
- I **beacon con slot**, l'ascolto a turni del nodo fra v2 e V3 e le risposte a slot dipendono da una base dei tempi comune.
- La **guardia** fra due turni è di **5 sigma** dell'orologio peggiore (decisione del 26/11/2026): più l'ora è incerta, più i turni si allungano. Senza un'ora sotto la guardia le funzioni a turni **restano disattivate** (paragrafo 7).

La precisione richiesta non è estrema ([applicazione.md](applicazione.md)): basta qualche decina di millisecondi con la guardia di 150 ms usata nelle prove.

## 2. Le sorgenti dell'ora e la loro incertezza
La scheda tiene **un solo orologio UTC** (`UtcClock`, `firmware/v3/src/clock.h`) e ci imposta sopra l'ora della **sorgente con l'incertezza minore in quel momento**.

| Sorgente | Da dove viene | Incertezza di partenza |
|---|---|---|
| **GPS di bordo con PPS** (T-Beam, Heltec con GPS) | ora NMEA e fronte dell'impulso al secondo | **5 ms** |
| **GPS di bordo senza PPS** | ora NMEA letta dalla seriale | 300 ms |
| **Telefono, fix GPS letto dall'app** (plugin Android `GpsTime`) | UTC e età del fix (`elapsedRealtimeNanos`) | 50 ms |
| **Telefono, ora di sistema** (NTP o GPS del sistema) | `C_TIME` dalla pagina o dall'app, ogni 5 minuti | 100 ms |
| **BEACON di un'altra stazione** | campo ora del BEACON (paragrafo 3) | incertezza del trasmettitore + 10 ms per salto |

Regole dell'orologio (provate in `tests/test_clock.cpp` e nei vettori `beacon.txt`):
1. **Vince l'incertezza minore.** Una nuova ora si adotta solo se la sua incertezza è minore o uguale a quella che l'orologio ha *adesso*; a parità vince la più recente.
2. **L'incertezza cresce nel tempo**: la deriva del quarzo vale **20 ppm** (valore di lavoro), cioè +12 ms ogni 10 minuti, +20 ms ogni 1000 s.
3. **Tetto** di 600 000 ms; incertezza 0 non è ammessa.
4. **Guardia di un turno = 5 sigma** (almeno 20 ms). Senza ora vale «infinito».
5. L'orologio ricorda anche i **salti**: 0 se la sorgente è propria (GPS, telefono), n se l'ora è arrivata dopo n BEACON.

## 3. Il BEACON con l'ora
Il BEACON passa da **7 a 16 byte** (decisione del 02/12/2026). Il formato da 7 byte (solo nominativo) **resta valido**: chi non ha un'ora buona manda ancora il beacon corto, e chi riceve un beacon corto non ne ricava l'ora.

| Byte | Campo | Note |
|---|---|---|
| 0 | intestazione `0x3D` | versione 3, tipo 13 |
| 1-6 | nominativo compatto | 6 bit per carattere, 8 caratteri |
| 7-10 | secondi Unix | 32 bit, big-endian: **inizio della trasmissione** |
| 11-12 | millisecondi | 0-999 (valori maggiori: frame scartato) |
| 13-14 | incertezza | 1-65535 ms (0: scartato) |
| 15 | salti | 0-255: salti dalla sorgente dell'ora |

Costo: a R10 il beacon da 16 byte dura **1,32 s** invece di **0,99 s** (+33 %), a R9 330 ms. Per questo chi non ha un'ora sotto 1 s di incertezza **non la mette**.

### Chi trasmette l'ora
Una stazione mette l'ora nel BEACON solo se:
- l'orologio è valido;
- l'incertezza **attuale** è **≤ 1000 ms**;
- i salti sono **≤ 4**.
L'ora scritta è quella dell'**inizio della trasmissione**, con l'incertezza **di quel momento** (già comprensiva della deriva dall'ultima impostazione) e gli stessi salti dell'orologio.

### Chi riceve l'ora
Il ricevitore conosce la durata in aria del frame (dalla lunghezza e dal gradino) e il momento in cui ha finito di riceverlo. Calcola:
- **ora UTC alla fine del frame = ora scritta + durata in aria** (arrotondata per eccesso al millisecondo);
- **incertezza = incertezza scritta + 10 ms** (partenza del frame e rilevamento in ricezione: un termine per salto);
- **salti = salti scritti + 1**;
e prova a impostare l'orologio con le regole del paragrafo 2 (vince l'incertezza minore). Se i salti arriverebbero a più di **4**, il BEACON non si usa.

Un esempio con i valori di lavoro: stazione 0 con GPS e PPS (5 ms) → stazione 1 a un salto **15 ms** → stazione 2 **25 ms** → stazione 3 **35 ms** → stazione 4 **45 ms**; a questi si aggiunge la deriva dall'ultimo aggiornamento. Con un beacon ogni 10 minuti la deriva pesa 12 ms: meno del termine di un salto.

## 4. Cosa succede a catena
- **Nessuna sorgente fissa:** l'ora è quella della stazione con l'incertezza minore *nella zona sentita*. Se due stazioni sentono la stessa sorgente, tengono la strada più corta (incertezza minore).
- **Anelli:** se A passa l'ora a B e B la ripropone ad A, l'incertezza è maggiore di quella che A già ha e **non viene adottata**: non servono altre regole contro gli echi.
- **Il GPS si spegne:** la catena **si tiene l'ora** con l'incertezza che cresce con la deriva (provato: 48-89 ms al minuto 60 dopo uno spegnimento al minuto 20), finché una stazione con un'ora migliore torna a farsi sentire.
- **Ora dal telefono:** una mobile senza GPS che si collega a un telefono prende l'ora di sistema o l'ora del fix GPS dell'app (comando `C_TIME`, [ble-telefono.md](ble-telefono.md)) e **da lì la propaga** ai vicini con i beacon.

## 5. Provato sul PC
**Simulatore** (`tools/sim_ora_beacon.py`, prova `tests/sim/test_ora_beacon.py`): linea di 6 stazioni, la 0 con GPS e PPS rinnovato ogni secondo, quarzi casuali ±20 ppm, errore di partenza e di rilevamento ±3 ms, perdita dei beacon 10 %, un beacon ogni 30 s, un'ora di simulazione.

| Stazione | Salti | Incertezza mediana | Errore massimo | Errore oltre l'incertezza |
|---|---|---|---|---|
| 0 | 0 | 5 ms | 1,0 ms | 0 |
| 1 | 1 | 16 ms | 6,0 ms | 0 |
| 2 | 2 | 27 ms | 10,0 ms | 0 |
| 3 | 3 | 38 ms | 14,0 ms | 0 |
| 4 | 4 | 49 ms | 15,0 ms | 0 |
| 5 | 5 | senza ora (limite di 4 salti) | | |

**L'incertezza dichiarata contiene sempre l'errore vero**: è il punto che conta. Il termine di 10 ms per salto è prudente rispetto ai ±6 ms di errore massimo per salto del modello.

**Con le Station vere** (`tests/test_testo_station.cpp`, 5 Station in fila sul mondo di prova, BEACON periodici dentro `medium.h`): a 1, 2, 3 e 4 salti l'incertezza è 17, 28, 39 e 50 ms e l'errore massimo **2 ms**; in **85 804 controlli** (uno a ogni passo dal minuto 2) l'errore non supera mai l'incertezza.

**Conformità C++/Python** (`vettori/beacon.txt`): **2020 controlli** su codifica e decodifica del BEACON a 16 byte, adozione, propagazione, rifiuto oltre i 4 salti, deriva.

## 6. Dove sta nel codice
| Cosa | File |
|---|---|
| Orologio UTC, sorgenti, deriva, guardia, salti | `firmware/v3/src/clock.h` (prova `tests/test_clock.cpp`) |
| Frame BEACON a 16 byte (codifica e decodifica) | `firmware/v3/src/mesh_group.h`, `tools/frame_mesh.py` |
| Regola di adozione e propagazione | `firmware/v3/src/beacon_time.h`, `tools/beacon_time.py` |
| BEACON periodico e adozione dentro la Station | `firmware/v3/src/medium.h` (`startBeacon`, `onBeacon`) |
| Comando seriale `BEACON ON|OFF` (di base spento sul mobile) | `firmware/v3/src/main_mobile.cpp` |
| GPS di bordo, PPS | `gps_board.h`, `pps.h`, `nmea.h` |
| Ora dal telefono (`C_TIME`, `E_CLOCK`, plugin `GpsTime`) | `ble_bridge.h`, `live_bridge.h`, `site/telefono.html`, `app/android-src/GpsTimePlugin.java` |
| Simulatore | `tools/sim_ora_beacon.py` |

## 7. Cosa fa una stazione quando l'ora non è abbastanza buona
- **Cancello dei turni:** il ping-pong (S e ripetitori) trasmette **solo se la guardia dell'orologio (5 sigma) non supera la guardia del GRUPPO**. Altrimenti sta zitta e controlla spesso. D non ha bisogno dell'orologio. Provato: con incertezza 100 ms e guardia 150 ms **nessuno trasmette**; con guardia 550 ms riparte.
- **Senza nessuna ora** (nessun GPS, nessun telefono, nessun beacon con l'ora): la stazione **non usa slot a orologio**. Può ancora **mandare i testi predeterminati e identificarsi**, con CAD e doppia copia ([invio-senza-gps-ntp.md](invio-senza-gps-ntp.md)). Le funzioni a turni restano disattivate e il mobile lo dice sul display e nel frame (incertezza non dichiarata).

## 8. Aperti
1. **Misurare** su schede i termini di incertezza: i **10 ms per salto**, i 20 ppm del quarzo dell'ESP32, i 5 ms del PPS, la latenza reale fra la fine del frame e il suo rilevamento (piano di prova P4 in [piano-prove-schede-v3.md](piano-prove-schede-v3.md)).
2. **Un'ora falsa:** il BEACON non è firmato. Una stazione che dichiara un'ora sbagliata con un'incertezza piccola può far scivolare le altre. Da decidere una difesa (per esempio rifiutare un'ora che si discosta dalla propria più di *incertezza propria + incertezza ricevuta + margine* quando la propria è già buona) o la firma del beacon dei nodi.
3. **Frequenza dei beacon con l'ora:** nelle prove un beacon ogni 30 s; la decisione di rete (mesh) è di un beacon ogni **10 minuti** con slot: con 20 ppm la deriva fra due beacon è 12 ms. Da scegliere con il traffico reale.
4. **Nodo con NTP** come sorgente (incertezza da definire) e **nodo come riferimento fisso** della zona.
5. **Collegamento in `main_mobile.cpp` del BEACON con l'ora e prova su schede**: il comando `BEACON ON` si compila solo in CI e non è mai stato eseguito.
6. **Quanti salti**: il limite di 4 è di lavoro; con 10 ms per salto a 4 salti l'incertezza è 45-50 ms, sufficiente per la guardia di 150 ms.

## 9. L'ora nei modi Voce: il nodo e il CQ della voce diretta (11/12/2026)
**Richiesta dell'autore:** l'ora comune serve anche alla voce diretta (slot della ricerca a R10), ma nei modi Voce nessuna Station ascolta i BEACON e il nodo non aveva nessuna ora. Due sorgenti nuove, compatibili fra loro (vince l'incertezza minore, come sempre):

1. **Il nodo come riferimento d'ora.** Il nodo prende l'UTC da **NTP** via Wi-Fi (`configTime`, `pool.ntp.org`, `time.google.com`, `time.cloudflare.com`), lo mette nel suo `UtcClock` con la nuova sorgente `ClockSource::Ntp` (**incertezza 100 ms**, valore prudente da misurare; si rinnova ogni 10 minuti) e **ogni 10 minuti** trasmette un **BEACON con l'ora** (16 byte, formato del paragrafo 3, nominativo `/N`, 0 salti) sul gradino della voce (R5). Non esce con un turno aperto, con un pacchetto da ripetere o a canale occupato (ritenta dopo 1 s); senza un'ora abbastanza buona (incertezza > 1000 ms) non manda niente. **Correzione dell'11/12/2026 (troppo invasivo):** il primo versione mandava il BEACON ogni minuto; ora è **ogni 10 minuti** (la cadenza decisa nello studio: con 20 ppm la deriva fra due beacon è 12 ms, meno di un salto) e il **primo esce da 5 a 25 s dopo l'avvio**, dal nominativo (due nodi non partono insieme). Si cambia con `ORA <minuti>` (0 = spento, 1-120, salvato). Sulle mobili l'adozione si scrive nel registro la prima volta e poi al massimo ogni 10 minuti. Il BEACON a R5 dura circa 26 ms in aria. Comando del nodo: `ORA` (sorgente, incertezza, BEACON mandati).
2. **La mobile ascolta i BEACON anche in voce.** Nei modi Voce la scheda controlla ogni frame prima della sessione: un BEACON con l'ora si adotta con `onBeaconTime` (+ durata in aria, +10 ms e un salto, al massimo 4 salti) e non conta come frame scartato. Nel registro: `[ora] BEACON di IU5HJU/N: ora adottata, 1 salti, incertezza 110 ms`. **Il BEACON a R10 (richiesta dell'autore, 11/12/2026):** il R5 lo sentono le mobili in **voce standard**; una mobile in voce diretta a riposo ascolta a **R10** e non lo sente. Perciò il nodo manda **un BEACON con l'ora anche a R10, una volta per periodo** (di base 10 minuti), a canale libero: libero a R5 e, dopo il cambio di gradino, libero anche a R10 (CAD); mai con la voce in corso. **Flag:** si può spegnere: `ORA R10 ON|OFF` (salvato; di base **acceso**), spunta «BEACON con l'ora anche a R10» nella pagina USB (`configura.html`) e nella pagina del nodo sulla rete di casa (campo `ora10`); `CFG` lo riporta (`ora10=`). Il flag spegne solo quello a R10: quello a R5 resta (si spegne con `ORA 0`).

**La regola di tempo dei nodi (diversa da quella delle mobili).** Le mobili in ricerca si annunciano in uno slot dell'orologio calcolato dal **nominativo**; un nodo ha un nominativo che può coincidere con quello di una mobile (`IU5HJU` e `IU5HJU/N`). Per non andare in conflitto **il ciclo da 10 s è diviso**: le mobili usano solo i **primi 8 s** (4 slot da 2 s, il CQ parte nei primi 0,2 s dello slot e dura al più 1,8 s) e gli **ultimi 2 s sono riservati ai nodi**. Il nodo manda il BEACON a R10 solo in quella finestra: nel ciclo da 10 s del periodo scelto dall'hash del **suo** nominativo (con `/N` e un sale: non è l'hash delle mobili; fra i 60 cicli di 10 minuti) e a un istante fra 8,1 e 8,4 s dentro il ciclo, anch'esso dal nominativo; parte entro 0,1 s da quell'istante. Il frame dura 1,32 s e finisce entro i 10 s. Serve un'ora valida (NTP), senza il nodo non manda nemmeno quello a R5. Canale a R10 occupato: ritenta nella finestra del ciclo dopo, al massimo 4 volte, poi lascia e ci riprova il periodo dopo. L'ora scritta è letta **dopo il CAD**. Due nodi con lo stesso hash si sovrappongono (poco probabile: 60 cicli × 4 istanti). A R10 il nodo è **sordo alla voce a R5** per circa 1,3 s più il CAD: per questo uno solo per periodo. `ORA` sul nodo mostra i due contatori e il flag.

**Regola automatica (11/12/2026).** Un nodo in altura con molto traffico di voce ha già le mobili sincronizzate dal beacon a R5, che sentono di continuo; il beacon a R10 serve a poche e costa alla voce circa 1,3 s di sordità (più il CAD) ogni periodo. Perciò: **se nel periodo precedente (10 minuti) il nodo ha sentito o trasmesso almeno N turni di voce, il beacon a R10 di quel periodo si salta.** Si decide una volta, quando arriva il ciclo del nodo (la finestra riservata, sopra). Contano gli **inizi di turno** sentiti in radio e quelli arrivati da Internet e trasmessi in radio (gli ultimi 64). **N di base 3**; **0 = non saltare mai**; massimo 50. Con poco traffico (un nodo di casa, qualche turno al giorno) il R10 esce sempre. La regola vale solo con il flag acceso: **il flag è l'interruttore generale, la regola decide periodo per periodo**. Il beacon a R5 non è toccato dalla regola. Si imposta con `ORA R10 SALTA <turni>` (salvato), con il campo «Salta il beacon a R10 se nel periodo ci sono almeno questi turni di voce» nella pagina USB e in quella di rete; `CFG` riporta `ora10n=`; `ORA R10` e `ORA` mostrano i beacon saltati e i turni del periodo. **Provato sul PC** (`tests/test_voice_repeater.cpp`: periodo calmo, periodo con 3 turni saltato, periodo dopo calmo di nuovo esce, soglia 0; `test_nodo_web.cpp`; le due pagine). **Non provato su schede**: la soglia di 3 turni in 10 minuti è un valore di partenza, da tarare con un nodo vero in altura.
3. **Il CQ della voce diretta porta l'ora.** L'annuncio di ricerca (VOCE_SESS tipo 5) ha, se chi lo manda ha un'ora buona, **9 byte in più** (secondi Unix 4, millisecondi 2, incertezza in ms 2, salti 1: come nel BEACON): 34 byte invece di 25, circa 1,8 s invece di 1,5 s in aria. Chi non ha un'ora la prende dal primo CQ sentito (`onTimeRef`: durata in aria, +10 ms, +1 salto, al massimo 4). Così la ricerca a slot funziona anche fra due mobili senza GPS né telefono, purché almeno una abbia avuto l'ora (per esempio dal nodo, passando prima dalla voce standard) e le altre la ricevano a catena.
4. **Chi passa dalla voce standard alla diretta porta con sé l'ora** (l'orologio resta nella scheda).

**Provato sul PC:** `tests/test_voice_repeater.cpp` (caso 19: BEACON del nodo ogni minuto, nessuno senza ora, formato), `tests/test_voice_direct.cpp` (caso 7 della ricerca: B senza ora prende l'ora dal CQ di A con 1 salto e incertezza 110 ms, errore sotto 50 ms; CQ da 25 e 34 byte; 4 salti non si adottano) e i vettori Python/C++ del CQ con l'ora (`CQT`, `CQTD`: codifica, decodifica e frame rovinati). **Non provato su schede:** né l'NTP del nodo, né il BEACON in aria a R5, né l'adozione nelle mobili. **Da fare/aperto:** misurare l'incertezza vera dell'NTP del nodo; un BEACON del nodo anche a R10 per le mobili in voce diretta a riposo (costa al nodo un breve cambio di gradino: da decidere); l'ora falsa (§8 punto 2) vale anche qui, il BEACON non è firmato.
