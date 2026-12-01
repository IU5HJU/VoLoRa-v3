# Il mio studio sovrapposto al sistema Mesh: differenze e punti di allineamento (30/11/2026)

> **Stato: analisi sui documenti e sui simulatori del progetto, nessuna misura su schede.** Confronta il sistema Mesh di [mesh-v3.md](mesh-v3.md) con gli studi del 30/11/2026 ([modalita-invio-v3.md](modalita-invio-v3.md), [simulatore-immagini.md](simulatore-immagini.md), [fontana-mobili.md](fontana-mobili.md), [studio-cq-immagini.md](studio-cq-immagini.md)). I numeri vengono dai simulatori e **non** sono confrontabili in assoluto fra le due famiglie (modelli di canale diversi): contano i rapporti.

## 1. La regola nuova dell'autore e che cosa cambia
**Punto-punto: ogni risorsa in campo collabora alla consegna al destinatario.** Il Mesh di oggi dice l'opposto per le stazioni lente: la regola "**pochi e veloci**" (23/11/2026) **esclude** chi imporrebbe un gradino lento. Le due cose si conciliano distinguendo **tre ruoli** invece di "dentro o fuori":

| Ruolo | Chi | Cosa fa |
|---|---|---|
| **Nucleo** | stazioni che reggono il gradino comune | trasmettono a turni al gradino comune (il gruppo di oggi) |
| **Riserva attiva** | stazioni più lente o più lontane | **non rallentano il nucleo**: ascoltano, tengono i pezzi e **entrano subito** se un membro cade o se il destinatario li sente meglio; possono servire un **tratto** diverso (altro salto, altra zona) con il **proprio** gradino |
| **Destinatari rimasti** | (CQ) stazioni escluse dalla media | ricevono dopo, con il **ritentativo** alla migliore e alla peggiore |

Così nessuna risorsa è inutile e **nessuna rallenta le altre**: è la parte che il Mesh già chiama RISERVA, resa **attiva**.

## 2. Le due logiche affiancate
| Aspetto | **Mesh** (mesh-v3.md) | **Il mio studio** (P2P, CQ, linea) | Differenza |
|---|---|---|---|
| Scoperta | BEACON, POLL, POLL-REPLY (livello 2) | HELLO a R10 con RSSI; HELLO CQ a slot | stessa idea, frame diversi |
| Adesione | RICHIESTA-RIPETITORI → OFFERTA a **slot dal nominativo (8)** con ascolto | HELLO CQ a **giri**: slot = `fmix32(CRC32 ^ giro)`, i già sentiti **tacciono** | collisioni gestite in due modi |
| Elenco dei partecipanti | **GRUPPO**: ordinato, con turno, ora UTC, AMMESSO/ESCLUSO/RISERVA | **OFFER con opzione 7**: ordinato, la **posizione è lo slot** | stessa struttura, due formati |
| Chi coordina | il **mittente**, con **VETO** del destinatario | il mittente (nessun veto) | il veto manca nello studio |
| Gradino comune | il membro **più debole**, esclusi i più lenti (N_min 2, T 1) | **media ponderata sul più debole**, dentro con 3 dB; esclusi serviti dopo | il Mesh scarta, lo studio recupera |
| Soglia di margine | 6 dB per ogni membro | 3 dB per chi sta dentro (gruppo CQ), 3 dB per la linea | **soglie diverse** |
| Turni | dal GRUPPO, orario UTC, guardia 5σ, turno ≥ 10 guardie (una **raffica**) | un frame per slot, guardia 4σ, **riuso ogni 3 stazioni** | granularità e **riuso spaziale** diversi |
| Salti | **massimo 2** (deciso 25/11) | fino a 8 in linea | la linea li supera |
| Passaggio dei pezzi | **due fasi in sequenza** (mittente ai ripetitori, poi al destinatario) | **sovrapposto** (il pezzo si rilancia appena arriva), ACK **implicito** | il Mesh stesso dichiara il limite |
| Ritrasmissione nel gruppo | **fontana** (ESI = contatore × M + posizione) | **selettiva** con STATUS; fontana solo per il CQ a molti | strade diverse |
| STATUS | del destinatario in **broadcast** con classifica per stazione | unione dei mancanti (CQ); ACK implicito (linea) | stessa idea |
| Caduta di un membro | passa uno di **riserva** | 3 finestre senza risposta e **esce**; nessuna riserva | stessa regola, stato diverso |
| Terminali nascosti | **turni + VETO** del destinatario (provato: 92 % contro 85 % con l'ascolto) | non ancora simulati nel CQ | **da allineare** |
| Identificativo oggetto | globale (CRC16 origine + contatore; 32 bit in RICHIESTA) | sessione casuale a 16 bit | **da allineare** |
| Nominativo nei frame | compatto: 6 byte, 6 bit per carattere | ASCII 1-12 caratteri | da allineare |

## 3. Cosa dicono i numeri sui punti che contano per le ritrasmissioni
**(a) La sovrapposizione fa la differenza, non l'ACK implicito.** Stesso canale, stessi turni (riuso 3), stesso ACK implicito, oggetto 5000 B, tempo fino all'ultima stazione:

| Margine fra vicine | Stazioni | Punto-punto di fila (oggi) | Turni + ACK implicito, **senza** sovrapposizione | **Pipeline sovrapposta** |
|---|---|---|---|---|
| 6 dB | 3 | 4 min | 5 min | **2 min** |
| 6 dB | 6 | 7 min | 12 min | **3 min** |
| 6 dB | 8 | 11 min | 18 min | **3 min** |
| 3 dB | 6 | 21 min | 25 min | **4 min** |
| 3 dB | 8 | 28 min | 35 min | **5 min** |

Senza sovrapposizione i turni **peggiorano** (due terzi degli slot restano vuoti). **Il Mesh a due fasi si comporta come la colonna centrale**: la sovrapposizione (che il documento del simulatore già indica come limite) vale **da 2 a 6 volte** secondo la lunghezza. Con **2 salti** il vantaggio è circa 2-3× (anche perché la pipeline evita il giro di HELLO, OFFER e STATUS per ogni salto); cresce con i salti.

**(b) La fontana non serve con un solo destinatario.** Nel Mesh la fase 2 ha **un** destinatario: lì la fontana costa il **3-27 %** in più della selettiva ([fontana-mobili.md](fontana-mobili.md)). Con più trasmettitori la selettiva **coordinata** dal GRUPPO (a ogni membro i pezzi con indice ≡ posizione) manda gli stessi frame di un trasmettitore solo (141 frame contro i 174 della selettiva a caso e i 120 della fontana, 4 ricevitori, R10); la fontana vince di poco **solo con più destinatari**. La decisione del 25/11/2026 ("fontana nei gruppi") nasce dal caso senza coordinamento: **con il GRUPPO il coordinamento c'è già**.

**(c) Il riuso dei turni è il punto fragile.** Riuso 2 non completa mai, riuso 3 sì; con **un buco** nella linea i turni dal numero di installazione possono **bloccare** tutto ([studio-cq-immagini.md](studio-cq-immagini.md), 4b). Il Mesh sa già chi sente chi (CONFERMA/VETO): da lì si può **calcolare** il piano dei turni.

**(d) Escludere senza recuperare non basta; recuperare conviene.** Gruppo da 4 ([simulatore-immagini.md](simulatore-immagini.md)): la prima versione (pesi sul margine, 6 dB, ritentativo alla migliore e alla peggiore) lascia fuori 2,4 stazioni su 4 e serve tutte e 4 solo in 18 prove su 30 (4,6 minuti); la regola scelta (pesi sul più debole, dentro con 3 dB) le serve tutte e 4 in 30 prove su 30 in 2 minuti. L'esclusione **permanente** del Mesh corrisponde al primo caso senza il ritentativo.

**(e) Ripetitori in parallelo a 2 salti (`tools/sim_ripetitori.py`, `tests/sim/test_ripetitori.py`, 30/11/2026).** S e D non si sentono; m ripetitori sentono entrambi. **Ping-pong:** i ripetitori sono in due gruppi; nello slot *t* S manda un pezzo di un ripetitore del gruppo che **ascolta** mentre **un** ripetitore dell'altro gruppo manda a D un pezzo che ha già (TX e RX si scambiano a ogni slot). Oggetto 5000 B, R9, 30 prove, tempo fino a D:

| Margini S-R / R-D | Ripetitori | Due fasi (Mesh oggi) | **Ping-pong** | Rapporto |
|---|---|---|---|---|
| 6 / 6 dB, separati | 2, 3, 4 | 97-99 s | **50-51 s** | **0,52** |
| 3 / 3 dB, separati | 2, 3, 4 | 120-123 s | **83-90 s** | 0,70-0,74 |
| 6 / 3 dB, separati | 2, 3, 4 | 47 frame, 2 min | **74 s** | 0,67-0,69 |
| 6 / 6 dB, **vicini** (si sentono quanto S) | 2, 3, 4 | 97 s | 96-99 s | 1,00 (nessun vantaggio) |
| 1 ripetitore | 1 | 96 s | 95 s | 1,00 (non può ricevere e trasmettere insieme) |

**Cosa mostra.** (1) Il guadagno è **reale e strutturale**: S e un ripetitore **parlano nello stesso slot** (S non è sentita da D, il ripetitore che trasmette non copre quello che ascolta), quindi il canale è usato due volte e il tempo **si dimezza** con buoni margini; con 3 dB la perdita di frame e i turni di STATUS riducono il guadagno a circa -30 %. (2) **Serve almeno 2 ripetitori che non si coprono**: se si sentono tra loro quanto sentono S (**vicini**) il frame di S viene coperto, la sovrapposizione va **spenta** e il tempo torna a quello delle due fasi. Il GRUPPO conosce già questi margini (CONFERMA, VETO e misura RSSI): **decide lui** se sovrapporre. (3) **Un solo ripetitore** non basta (non riceve e trasmette insieme). (4) "Tutto a tutti" (ogni ripetitore riceve l'oggetto intero) **non costa nulla** nelle due fasi perché S trasmette in broadcast; nel ping-pong un ripetitore sente solo i pezzi del **proprio gruppo**: la **riserva attiva** vale **dentro il gruppo**, non fra i due gruppi.
**Caduta di un ripetitore** (uno dei m cade a 20 s, il GRUPPO lo dichiara caduto dopo 2 finestre senza HAVE e riassegna i pezzi, preferendo chi li ha già nel gruppo; 6/6 dB, separati, 40 prove). Tempo mediano (due fasi / ping-pong), senza e con caduta:

| Ripetitori | Senza caduta | Con una caduta | Margini 3/3 dB con caduta |
|---|---|---|---|
| 2 | 99 / **50 s** | 117 / **127 s** | 145 / 151 s |
| 3 | 100 / **51 s** | 111 / **89 s** | 152 / **112 s** |
| 4 | 101 / **51 s** | 110 / **86 s** | 157 / **106 s** |

**Cosa mostra la caduta.** Con **2 ripetitori** il ping-pong perde tutto il vantaggio: il superstite è solo, non può ricevere e trasmettere insieme e **non ha i pezzi dell'altro gruppo** (S deve rimandarli): 127 s contro 117 s delle due fasi, che hanno "tutto a tutti". Con **3 o 4** il vantaggio resta (circa -20 % con 3, -22 % con 4) perché c'è un compagno nello stesso gruppo che **ha già i pezzi** (riserva nel gruppo). Il tempo della caduta (10, 20 o 35 s) cambia poco. **Implicazione per la decisione di adottare la riserva attiva:** nel ping-pong la riserva efficace è **dentro il gruppo**: servono **almeno 3 ripetitori** (2 nello stesso gruppo) perché una caduta non cancelli il guadagno; con 2 conviene restare alle **due fasi**.
**Limiti:** il rilevamento della caduta è semplice (2 finestre senza HAVE), margini fissi, HAVE e STATUS a slot semplificati, perdite indipendenti, una sola caduta, nessuna misura su schede.

## 4. Dove conviene allinearsi (in ordine di guadagno atteso)
1. **Una sola struttura per l'elenco dei partecipanti: il GRUPPO.** L'OFFER con opzione 7 e il frame GRUPPO fanno la stessa cosa. Si tiene il **GRUPPO** (ha già turno, ora UTC, AMMESSO/ESCLUSO/RISERVA, VETO) e si dichiara che **P2P con ripetitori, CQ di gruppo e linea** lo usano allo stesso modo. *Guadagno: un solo codice, una sola prova; nessun cambio di comportamento.*
2. **Passaggio sovrapposto al posto delle due fasi** per le catene **da 3 salti in su** e come **opzione** per 2. Ogni membro rilancia il pezzo **nel proprio turno appena lo ha** (TX subito dopo RX). *Guadagno: da 2 a 6 volte; costo: i turni diventano per frame o per piccola raffica e serve il **piano dei turni** del punto 3.*
3. **Piano dei turni dal grafo di ascolto**, non dal numero: il destinatario e i membri dicono chi sentono (CONFERMA/VETO + misura RSSI), il mittente calcola le **classi di turno** con **riuso spaziale** (distanza minima 3 stazioni) e le scrive nel GRUPPO. *Evita il blocco con un buco; guadagno diretto dal riuso.*
4. **Ritrasmissione: selettiva coordinata per il punto-punto, fontana per il CQ.** Assegnazione dei pezzi per posizione nel GRUPPO (nessun doppione), STATUS del destinatario in broadcast, **ACK implicito** ascoltando il membro a valle. Fontana solo dove i ricevitori sono molti o ignoti (CQ, bollettini). *Risparmio: i 1,6 simboli per generazione e il decodificatore su ESP32 per il caso più frequente.*
5. **Soglie e parametri unici.** Un solo margine per far entrare un membro (proposta: **6 dB** per i ripetitori di una catena, **3 dB** per i ricevitori CQ), guardia **5σ** ovunque (lo studio usava 4σ), **3 finestre di silenzio** = fuori, **isteresi 3 dB** per rientrare. *Meno parametri da tarare sul campo.*
6. **Riserva attiva** (par. 1): chi è escluso dal nucleo non tace del tutto ma **ascolta e tiene i pezzi**; per i destinatari CQ esclusi vale il ritentativo alla migliore e alla peggiore, con la conferma dell'operatore.
7. **Identificativi e nominativi.** Un solo **identificativo globale dell'oggetto** (32 bit) in tutti gli invii; nominativo **compatto** (6 byte) nelle opzioni dei frame lunghi a R10 e oltre, ASCII solo dove serve.
8. **Salti oltre 2 solo con un profilo "linea di emergenza"**, scelto dal mittente; il campo salti (3 bit) arriva a 7. Il limite di 2 resta il predefinito.
9. **Terminali nascosti nel CQ:** usare gli stessi turni e lo stesso VETO del Mesh (già provati sul simulatore) e simulare il CQ con ricevitori che non si sentono, come studiato per il Mesh.

## 5. Cosa non so ancora
- Più cadute insieme, rilevamento della caduta più sottile e riserva fra i due gruppi (rimandare ogni pezzo a entrambi i gruppi dimezzerebbe il vantaggio): non studiati.
- Gli effetti dell'**errore dell'orologio** sul riuso spaziale dei turni sono simulati solo con la guardia (nessuna sovrapposizione parziale).
- I numeri del confronto (a) usano un canale stimato e un solo oggetto da 5000 B: i rapporti sono più affidabili dei valori assoluti.
- Nessuna parte è provata su schede.

## 6. Decisioni dell'autore (30/11/2026)
| Domanda | Risposta |
|---|---|
| Mesh a due fasi o sovrapposizione fino a 2 salti | **Sovrapposizione anche a 2 salti**: il pezzo si rilancia nel proprio turno appena arriva |
| Ritrasmissione nel gruppo | **Selettiva coordinata nel punto-punto, fontana nel CQ**: pezzi assegnati per posizione nel GRUPPO, STATUS del destinatario in broadcast, ACK implicito |
| Riserva attiva | **Adottata** come terzo ruolo nel GRUPPO |
| Soglie di margine | **6 dB per le catene di ripetitori, 3 dB per i ricevitori CQ** |

**Conseguenze da realizzare (nessuna è ancora nel firmware né nei frame):** (1) i turni del GRUPPO diventano per frame o piccola raffica, con ripetitore che passa da RX a TX nel turno successivo; (2) il piano dei turni si calcola dal grafo di ascolto (CONFERMA, VETO e misura); (3) il campo di stato RISERVA del GRUPPO vale "ascolta e tiene i pezzi"; (4) l'assegnazione dei pezzi ai membri è per posizione nel GRUPPO; (5) la decisione del 25/11/2026 "fontana nei gruppi di ripetitori" cambia in "fontana nel CQ".
**Verificato il 30/11/2026 (punto (e) del par. 3):** il guadagno a 2 salti con ripetitori in parallelo c'è (tempo da 0,52 a 0,74 volte) **solo se i ripetitori non si coprono tra loro e sono almeno 2**; con ripetitori vicini la sovrapposizione va spenta. **Caduta di un ripetitore studiata** (punto (e)): con almeno 3 ripetitori il vantaggio resta (riserva nel gruppo), con 2 si perde: con 2 ripetitori si resta alle due fasi.

## 7. Decisioni sul ping-pong (30/11/2026)
| Domanda | Risposta |
|---|---|
| Chi sceglie fra ping-pong e due fasi | **Il mittente nel GRUPPO**: ping-pong se ci sono **almeno 3 ripetitori che non si coprono** fra loro, altrimenti due fasi; il destinatario può mettere il veto |
| Caduta di un ripetitore | **Dichiarato caduto dopo 2 finestre senza HAVE**; il GRUPPO riassegna i pezzi (di preferenza a chi li ha già nel gruppo) con un frame di aggiornamento |
| Durata del turno | **Un frame per slot**, come simulato (guardia 5σ dell'orologio del peggiore dei membri) |

**Conseguenze sul GRUPPO (da fissare):** il frame deve dire (1) la **modalità** (due fasi o ping-pong), (2) la **guardia** in uso, (3) una **revisione** per gli aggiornamenti dopo una caduta. La posizione di ogni membro nell'elenco ADMIT dà il **gruppo** (pari o dispari) e il **proprietario dei pezzi**; i membri RISERVA ascoltano e tengono i pezzi ma non trasmettono finché non entrano. **Formato deciso:** vedi il punto 8.

## 8. Formato del GRUPPO (deciso il 30/11/2026, fatto nel riferimento Python)
- Dopo il numero di membri ci sono **3 byte fissi**: **modalità** (0 due fasi, 1 ping-pong), **guardia** in unità di 10 ms (5σ dell'orologio del peggiore dei membri) e **revisione** (0 al primo invio, +1 a ogni aggiornamento). Il GRUPPO passa da **16 + 7n a 19 + 7n byte** (33 con due membri). `tools/frame_mesh.py` (`enc_group`, decodifica), `tests/sim/test_frame_mesh.py`.
- **Aggiornamento dopo una caduta:** lo stesso frame GRUPPO con **revisione + 1** e lo stato del membro caduto portato a ESCLUSO; chi ha una revisione più vecchia aggiorna. Il destinatario può ancora mettere il veto.
- **Funzioni di supporto** (stesse regole simulate): `group_admit` (gli AMMESSI nell'ordine dei turni), `piece_owner` (i pezzi alternano i gruppi pari e dispari e ruotano nel gruppo) e `scegli_modalita` (ping-pong con almeno 3 ripetitori ammessi che non si coprono, altrimenti due fasi).
- **Codici:** il valore 1 del campo codice indica ora la **selettiva coordinata** (pezzi assegnati per posizione); la fontana (2) resta per il CQ.
- **Non ancora nel firmware C++**, nessuna prova su schede; i frame mesh non hanno ancora vettori di conformità col C++.

## 9. L'orologio dei turni (30/11/2026)
**Regola dell'autore:** una scheda **senza GPS** collegata al cellulare via Bluetooth usa l'**NTP o il GPS del cellulare**; con GPS di bordo vale la sorgente con l'incertezza minore. **Decisioni:** incertezza dichiarata dal telefono (100 ms per NTP o ora di sistema, 50 ms per il GPS), crescita di 20 ppm, guardia dei turni = 5 sigma. Con 100 ms la guardia è **0,5 s**: dal simulatore dei turni ([simulatore-mesh.md](simulatore-mesh.md)) un turno da 2 s rende circa il 93 % con questa precisione, da 10 s oltre il 96 %; nella linea di stazioni (un frame per slot) la guardia di 0,5 s porta il tempo da 5 a 9 minuti. **Per questo conviene un'ora più precisa** (GPS di bordo con PPS, ora del fix GPS dell'app): guardia di 25-250 ms. Implementazione: `firmware/v3/src/clock.h`, comando `C_TIME` (docs/ble-telefono.md).

**Aggiornamento (1/12/2026):** con il **PPS** del T-Beam (5 ms) la guardia scende a **25 ms**; l'**ora del fix GPS dell'app Android** (plugin `GpsTime`, età del fix sul tempo monotono) evita l'orologio di sistema, ma il ritardo della scrittura Bluetooth domina: l'incertezza realistica di un'ora dal telefono resta di decine di ms. Nessuna prova su schede né su un telefono.

## 10. Frame HAVE (1/12/2026, proposta; fatto nel riferimento Python)
- **Cos'è:** sottotipo mesh **14/10, 18 byte**: un ripetitore dice al mittente **cosa ha** (id oggetto 2, **revisione** del GRUPPO 1, **base** 2, **mappa** a 64 blocchi 8, RSSI 1, SNR 1, perdita % 1). Il **destinatario** continua a usare lo STATUS già definito (broadcast: i ripetitori lo ascoltano).
- **L'unità è il blocco, non il pezzo da 16 byte:** un frame DATA porta *k* pezzi consecutivi, quindi l'assegnazione ai gruppi pari/dispari e ai membri (`piece_owner`) vale **per blocco** (frame). La HAVE e lo STATUS contano blocchi.
- **base** = primo blocco **di sua competenza** (secondo il GRUPPO in vigore) che manca; la **mappa** copre i 64 blocchi da base, di chiunque sia la competenza (un ripetitore tiene anche i blocchi del suo gruppo: riserva nel gruppo). Il mittente, che conosce la competenza, ricostruisce **tutti** i blocchi di competenza prima di base (`have_unpack`).
- **Slot:** nella fase di STATUS dopo ogni finestra (16 slot di dati), uno slot per **ogni membro del GRUPPO** (AMMESSI, poi RISERVA) nell'ordine dell'elenco e poi lo STATUS del destinatario. Chi non risponde per 2 finestre è dichiarato caduto (revisione + 1).
- **Prova:** `ping_pong` del simulatore dei ripetitori usa le HAVE vere (codificate e decodificate) al posto di un insieme: stessi tempi (50 s contro 97 s a 6/6 dB con 2 ripetitori); anche con 20 kB (84 blocchi, oltre la mappa da 64) il ping-pong completa e resta circa il doppio più veloce (215 s contro 393 s).
- **Deciso dall'autore (1/12/2026):** HAVE come **sottotipo nuovo 14/10 da 18 byte** e slot di risposta **dalla posizione nell'elenco del GRUPPO** (ammessi, poi riserva).
- **Non fatto:** firmware C++, vettori di conformità, nessuna prova su schede.

## 11. Grafo di ascolto (1/12/2026; fatto nel riferimento Python e nel simulatore)
**Decisioni dell'autore:** (1) **giro di ascolto a slot** dopo il GRUPPO provvisorio: ogni membro manda un BEACON (7 byte, R10) nel proprio slot, gli altri ne misurano RSSI e SNR e li riportano al mittente con una **GRAFO** (sottotipo 14/11, 4 + 3n byte); anche il destinatario risponde con la sua GRAFO; (2) **si coprono** i due ripetitori se l'incrocio supera il margine del mittente meno **6 dB**; (3) **durante l'invio** la modalità cambia dalle HAVE: **due finestre di fila con perdita oltre il 20 %** dei frame di S ai ripetitori con il ping-pong acceso → due fasi (GRUPPO con revisione + 1); il ritorno al ping-pong solo con un nuovo giro di ascolto e **3 dB di isteresi**.
**Cosa ricava il mittente** (`tools/grafo_ascolto.py`, `decidi`): il **gradino** più veloce a cui almeno 2 ripetitori hanno 6 dB verso il mittente **e** verso il destinatario (AMMESSI; chi ha almeno 3 dB è RISERVA); le **coppie che si coprono**; poi i **gruppi** 0 e 1 del ping-pong: i ripetitori che si coprono vanno **nello stesso gruppo** (chi ascolta non è coperto da chi trasmette); con meno di 3 ammessi, o se tutti si coprono, **due fasi**. Costo del giro di ascolto a R10: circa 7 s con 2 ripetitori, **14 s con 4**, 21 s con 6 (un BEACON più una GRAFO per ogni membro).
**Un'osservazione importante:** il grafo usa l'**SNR**, non l'RSSI. L'RSSI nei frame è un intero a 8 bit che **si ferma a -128 dBm**, mentre a R9-R10 si sente fino a -132/-137 dBm (e a R14 oltre): sotto -128 dBm l'RSSI nei frame V3 è **saturato**. L'SNR (fino a -20 dB) basta e dà l'RSSI con il rumore di fondo del gradino. *La stessa saturazione riguardava l'RSSI nella risposta all'HELLO, nello STATUS e nel PROBE-REPORT: **corretto il 1/12/2026** nel riferimento Python e nel firmware C++ (livello stimato = SNR + rumore di fondo sotto -127 dBm, vedi [protocollo-immagini.md](protocollo-immagini.md), punto 7). Effetto nel simulatore: con segnale costante da -129 a -137 dBm quasi nessuna differenza; cambiano 17 dei 134 scenari di riferimento, dove il livello oscilla sotto -128 dBm e il mittente ora è più prudente (88 riusciti contro 90).*

**Risultati** (`python3 tools/sim_grafo.py`, 4 ripetitori, 6 dB, R9, 5000 B, 30 scenari per caso; ogni coppia è "vicina" con la probabilità indicata; tempo mediano, tutti completati):

| Coppie vicine | Adattivo (ascolto + decisione) | Ingenuo (gruppi pari/dispari, nessun ascolto) | Due fasi | Ping-pong scelto |
|---|---|---|---|---|
| 0 % | 65 s | **51 s** | 99 s | 30/30 |
| 20 % | **66 s** | 83 s | 99 s | 28/30 |
| 40 % | **73 s** | 90 s | 99 s | 18/30 |
| 70 % | 2 min | 2 min | 99 s | 5/30 |
| 100 % | 2 min | 2 min | 99 s | 0/30 |

**Cosa mostra.** (1) Con ripetitori **separati** l'ascolto costa circa **14 s** (65 s contro 51 s) ma resta molto meglio delle due fasi (99 s). (2) Con **qualche coppia vicina** l'adattivo vince sull'ingenuo (66 contro 83 s, 73 contro 90 s): sceglie i gruppi in modo che chi si copre stia insieme. (3) Con **molte coppie vicine** il ping-pong non conviene e l'adattivo ripiega sulle due fasi **perdendo l'ascolto** (circa +14 s): l'ingenuo, con gruppi sbagliati e due finestre perse, finisce uguale. (4) **Se la copertura compare a metà invio** (a 20 s, 4 ripetitori, 6 dB) il rilevamento richiede almeno **due finestre** (circa 75 s a R9): per oggetti brevi l'invio finisce prima; il tempo (2 min) resta quello delle due fasi, non peggio.
**Limiti:** margini uguali per tutti i ripetitori e coperture casuali indipendenti, nessuna perdita dei frame GRAFO e BEACON (il giro non si ripete), nessuna misura, nessun firmware C++.

## 12. Porting in C++ (stato al 01/12/2026)

Portato nel nucleo C++ del firmware V3 e provato contro i vettori del riferimento Python (solo PC/CI, **nulla provato su schede vere**):

- `firmware/v3/src/mesh_group.h`: BEACON, GRUPPO, HAVE, GRAFO, `slotOf`, `pieceOwner`, `chooseMode`, grafo di ascolto e `decide` (1115 controlli contro `vettori/mesh.txt`).
- Ricevitore in `img_proto.h`: invio indirizzato (opzione 5), CQ di gruppo (opzioni 6 e 7), silenzio dei non destinatari, rifiuto, slot di risposta (1996 controlli contro `vettori/rxgruppo.txt`). Lo slot vale solo per la sessione di gruppo in corso.
- Livello stimato da RSSI e SNR (`levelDbm`, RSSI saturo a -127 dBm) contro `vettori/livello.txt`.

Aggiunti il 01/12/2026 (solo PC):
- `medium.h`: risposte a slot temporizzate nel CQ di gruppo (ora + guardia + slot × (durata del frame di risposta + guardia)); punto-punto invariato. Prova: `tests/test_slot.cpp` (15 controlli).
- `group_tx.h`: le decisioni del mittente di gruppo, cioè media ponderata (`weightedSplit`), unione degli STATUS dei partecipanti (`GroupAcks`) e stazioni da ritentare (`retryTargets`); 1357 controlli contro `vettori/gruppotx.txt`.

- Mittente del CQ di gruppo in `img_proto.h` e `medium.h`: HELLO a giri con slot e known-list, OFFER con l'elenco, PROBE, MODE-SET, STATUS e DONE a slot (azioni `GExchange`, `GProbe`, `GModeSet`, `GStatus`; il mittente riconosce lo slot dall'istante di inizio del frame); uscita dal gruppo dopo 3 finestre di silenzio; elenco dei ritentativi (`retryTargets`). Prova: `tests/test_gruppo.cpp` sul mondo a N stazioni `tests/sim_world_n.h` (46 controlli: 1-4 ricevitori alla pari, uno debole che resta dentro o fuori, uno che sparisce a metà).

Differenze volute dal riferimento Python: nel gruppo chi perde l'ultimo frame di una finestra **tace** (niente STATUS a timer fuori dal proprio slot: si scontrerebbe con gli altri; ci pensa la ripetizione del mittente); i tempi del mezzo C++ sono quelli veri (commutazioni, guardie), quindi più lunghi di quelli del simulatore Python (4 ricevitori a -100 dBm, 3000 B: circa 90 s contro 66 s). La media ponderata è la stessa: a livelli al limite (-127/-129 dBm) la stazione debole resta dentro o fuori secondo il rumore della misura.

Ancora **non in C++**: il **ping-pong**. In Python (`tools/sim_ripetitori.py`) è uno studio a livello di slot, senza frame: non esiste un ruolo di ripetitore nel protocollo delle immagini (come il ripetitore riceve i pezzi, manda HAVE, fa il turno, ritrasmette). Va prima deciso, non è un semplice porting.

## 13. Ruolo di ripetitore nel protocollo immagini (decisioni del 01/12/2026, ancora da realizzare)

Il ping-pong di `tools/sim_ripetitori.py` è uno studio a slot senza frame. Per portarlo nel protocollo si è deciso:

- **Ingresso:** il ripetitore R è nell'elenco dell'OFFER di S (con un flag di ruolo «ripetitore»); risponde ACCEPT nel suo slot, riceve i DATA come un ricevitore e manda HAVE nel suo slot.
- **Turni:** li decide il frame GRUPPO di S (modalità, guardia, revisione, elenco); tutti li ricavano dall'orologio e dalla posizione nell'elenco, senza altri scambi.
- **Verso D:** ogni R apre una **sessione propria** con D (HELLO e OFFER propri), subito dopo il GRUPPO e prima dei dati; i parametri vengono dal GRUPPO.
- **Unione in D:** D riconosce lo stesso oggetto da dimensione, numero di pezzi, livelli e **CRC** identici e tiene **una sola mappa** dei pezzi.
- **STATUS di D:** porta la mappa unita, nella sessione del ripetitore che ha appena trasmesso; S e gli altri R lo sentono e aggiornano ciò che D ha già.
- **Metodo:** prima il riferimento Python a frame (S, 2-4 R, D) col simulatore a stazioni, poi il C++ con vettori e mondo a N stazioni.

### Stato al 01/12/2026 (sera)

- **Riferimento Python a frame:** `tools/sim_ripetitori_frame.py` (prova: `tests/sim/test_ripetitori_frame.py`). GRUPPO in modalità ping-pong, OFFER con elenco e ruoli (`OPT_ROLE` = 8, un byte per partecipante: 0 ricevitore, 1 ripetitore), sessione propria di ogni ripetitore con D, D che unisce le sessioni dal CRC e tiene una sola mappa, HAVE veri, STATUS con la mappa unita. D riceve l'oggetto intero con CRC giusto in tutte le prove (3 e 4 ripetitori, S-R e R-D a 6 e a 3 dB, e con un ripetitore che cade). I tempi sono quelli dello studio a slot più l'avvio (GRUPPO, OFFER, ACCEPT e le sessioni con D: da +9 a +15 s a 6 dB), cioè 60 e 64 s contro 51 s a 6 dB, 2 minuti contro 2 minuti a 3 dB.
- **Regola del ripetitore nel ricevitore** (Python `Receiver.is_relay_for`, C++ `Receiver::isRelayFor`): un OFFER destinato a un altro nominativo non si ignora se sono nell'elenco con il ruolo 1. 1085 passi di `rxgruppo.txt`, di cui 147 OFFER con ruoli.
- **Portato in C++ (02/12/2026, solo PC):**
  - `pingpong.h`: le decisioni di uno slot (`selectSlot`: il blocco di S, il ripetitore che manda a D e il suo blocco, il turno; `ownersDyn`: i proprietari dei blocchi tra i ripetitori vivi), come funzioni pure di `tools/pingpong.py`; 6293 controlli contro `vettori/pingpong.txt`.
  - Fusione delle sessioni in D dentro il `Receiver` (Python e C++): un OFFER con lo stesso oggetto (dimensione, pezzi, livelli, CRC) in un'altra sessione mentre se ne riceve già uno riceve solo ACCEPT, senza ricominciare: una mappa sola.
  - `tests/test_pingpong_world.cpp`: la scena completa con i `Receiver` veri (OFFER con ruoli, sessione di ogni ripetitore con D, DATA, HAVE, STATUS) e l'oggetto intero con CRC giusto in D: 10/10 a 6 e a 3 dB con 3 e 4 ripetitori; tempi mediani 69, 73, 142 e 134 s contro 60, 64, 120 e 120 s del riferimento Python (circa +15 %: i frame veri sono più lunghi). Gli slot e le perdite li governa il programma di prova.
- **Ancora non in C++:** il motore **a orologio** dentro le stazioni (la classe del ripetitore e il mittente di ping-pong in `medium.h`, con i turni ricavati dal GRUPPO e dall'ora UTC invece che da un programma che vede tutto), il giro di ascolto e la caduta di un ripetitore.

### Motore a orologio: riferimento Python (02/12/2026)

Decisioni prese oggi: turno dei ripetitori verso D a **rotazione fissa dall'orologio** (in ogni slot ascolta il gruppo `slot % 2`; trasmette il ripetitore in posizione `(slot // 2) % n` fra i vivi dell'altro gruppo, se ha un blocco; altrimenti lo slot resta vuoto); slot ricavati da **ora UTC, start_utc e guardia del GRUPPO**; **D manda lo STATUS dopo il frame di fine finestra** (il ripetitore dell'ultimo slot manda sempre un frame con il flag di ultima finestra, anche vuoto), aspettando gli slot delle HAVE. Finestra = 16 slot DATA + una HAVE per ripetitore + lo STATUS.

`tools/sim_pingpong_clock.py` (prova: `tests/sim/test_pingpong_clock.py`): S, ripetitori e D come stazioni **indipendenti**, ognuna con il proprio scarto d'orologio; una radio che trasmette non sente. Risultati (5000 B, R9): con scarti fino a ±50 ms e guardia 150 ms l'oggetto arriva intero in tutte le prove, in tempi vicini a quelli del programma che vede tutto (54-57 s contro 51 s a 6 dB; a 3 dB da 97 a 106 s contro 93-106 s). Oltre la guardia i frame si perdono (a ±300 ms con guardia 150 ms riesce circa la metà); con la guardia pari a due volte lo scarto torna a 11 prove su 12. Quindi la guardia del GRUPPO va tenuta almeno sopra la differenza massima fra gli orologi (5 sigma del peggiore, come deciso il 26/11).

Due cose emerse che il motore deve fare, da confermare: (1) un ripetitore che non sente gli STATUS di D **non azzera** i blocchi già mandati a ogni finestra, altrimenti rimanda sempre i primi e non arriva mai agli ultimi: si azzera solo dopo uno STATUS sentito, e a giro finito ricomincia; (2) lo stesso vale per S con le HAVE. Senza cadute di ripetitori (versione 1).

**Regola dei blocchi già mandati: confermata il 02/12/2026.**

**Portato in C++ (02/12/2026, solo PC):** `firmware/v3/src/pp_engine.h` con tre oggetti indipendenti, `PpS`, `PpRelay` e `PpD`, che ricevono l'ora locale (`poll(ora, &tx)`, `next()`) e i frame sentiti (`onRx`) e non conoscono nulla dell'altro. Prova: `tests/test_pingpong_clock.cpp`, un mondo a 5-6 stazioni con orologi sfasati (±5 e ±50 ms) in cui una radio che trasmette non sente: oggetto intero con CRC giusto in tutte le prove (8 su 8 per ciascun caso), mediane 54 e 57 s a 6 dB con 3 e 4 ripetitori, 94 e 88 s a 3 dB, in linea con il Python; a ±300 ms con guardia 150 ms riescono 5 prove su 12, con guardia 650 ms 12 su 12. Il riferimento non è a vettori ma a confronto dei risultati, perché lo scenario dipende dal canale casuale.

**Non ancora fatto:** l'aggancio dentro `Station` (`medium.h`) alla radio vera, all'`UtcClock` e al `Link` (gradino); la guardia e `start_utc` dal frame GRUPPO ricevuto invece che da `Cfg`; le cadute di ripetitore; l'apertura delle sessioni (HELLO/OFFER dei ripetitori a D) dentro il motore.

### Cadute di ripetitore nel motore a orologio (02/12/2026)

Python (`tools/sim_pingpong_clock.py`, prova `tests/sim/test_pingpong_clock.py`) e C++ (`pp_engine.h`, prova `tests/test_pingpong_clock.cpp`, 8 prove per caso su 8 complete):
- la finestra ha uno **slot di controllo** iniziale (lunghezza di una HAVE) in cui S manda il GRUPPO se è cambiato; dopo un cambio lo ripete per **tre finestre**;
- **due finestre senza HAVE** di un ripetitore: S lo dichiara caduto, passa a **revisione + 1**, ricalcola i proprietari dei blocchi fra i vivi con la stessa regola per tutti (senza la conoscenza delle HAVE, che ha solo S) e dimentica ciò che sapeva dei ripetitori (valeva per i vecchi proprietari);
- un ripetitore cambia vista (vivi e proprietari) solo quando sente un GRUPPO di revisione maggiore; S **non legge le HAVE di chi segue ancora una revisione vecchia** (i suoi blocchi di competenza non sono quelli di S) ma le conta come «è vivo»;
- costo misurato (5000 B, R9, 6 dB, un ripetitore cade a 20 s): 2 minuti contro circa 55 s senza caduta, in gran parte per le due finestre di rilevamento (una finestra dura circa 45 s a R9). In C++ 104-127 s.
Limite noto: i blocchi del caduto passano a un altro ripetitore che **non li ha** (S li rimanda); la «riserva attiva» deciso il 30/11 non è ancora nel motore.

### Il motore dentro la Station (02/12/2026)

`medium.h` ha ora i tre ruoli del ping-pong dentro la `Station`: `startPingPongS`, `startPingPongRelay` e `startPingPongD`, con `setClock(UtcClock*, scarto)`. Il ruolo usa l'ora UTC dell'`UtcClock` (non il tempo del mondo di prova) e la radio della Station (`onRx`, `onTxDone`, `poll`, `nextWake`); mentre è attivo il collegamento a gradini (ricerca, negoziazione) è sospeso e il gradino resta quello del GRUPPO. **Finché l'orologio non è sotto la guardia del GRUPPO (5 sigma ≤ guardia) S e i ripetitori stanno zitti**; D non ha bisogno dell'orologio.

Prova `tests/test_pingpong_station.cpp`: Station vere con radio sul mondo a N stazioni, ognuna con il proprio `millis()` e il proprio errore d'ora (±5 e ±25 ms): 6 prove su 6 complete per ogni caso, mediane 55 e 63 s a 6 dB (3 e 4 ripetitori) e 105 e 96 s a 3 dB, come il motore isolato. Con incertezza dichiarata di 100 ms e guardia 150 ms nessuno trasmette (orologio sospeso); con guardia 550 ms riparte (3 prove su 4 o più).

Corretto in `pp_engine.h`: la HAVE di un ripetitore veniva attribuita con `start_utc = 0` (con un `T0` vero lo slot sarebbe stato sbagliato).

Ancora da fare: l'apertura delle sessioni dei ripetitori con D dentro la Station (oggi nei test le OFFER sono consegnate a mano ai `Receiver`), l'invio del GRUPPO di avvio da parte di S e il suo ascolto da parte dei ripetitori (oggi `Cfg` è passato dal chiamante), le cadute di ripetitore con le Station, l'aggancio in `main_mobile.cpp` e il nodo.

### Avvio del ping-pong dentro le Station (02/12/2026)

Decisioni (domande): D impara dall'OFFER di ogni ripetitore, con la **nuova opzione 9** (3 byte: numero di ripetitori, guardia in unità di 10 ms, gradino), quanti sono e a che gradino passare; `start_utc` del GRUPPO = fine stimata dell'apertura (senza una conferma di «pronto»).

Realizzato in `medium.h` (prova `tests/test_pingpong_setup.cpp`, nessuna OFFER consegnata a mano):
- **S** (`startPingPongGroup`): manda l'OFFER con destinatario, elenco e ruoli; ascolta gli ACCEPT a slot; manda il GRUPPO (modalità ping-pong) **due volte** con `start_utc` = ora + due GRUPPO + 10 s per ripetitore + 3 s; poi parte il suo motore (5 s prima dell'inizio passa al gradino del ping-pong). Entrano nel GRUPPO solo i ripetitori che hanno risposto.
- **Ripetitore** (`armRelay`): sente l'OFFER con ruolo, risponde ACCEPT nel suo slot (corretto: anche senza HELLO a slot la risposta va nel proprio slot, in Python e in C++), poi dal GRUPPO ricava posizione, guardia, gradino e `start_utc`; apre da solo la sessione con D (HELLO, OFFER con opzione 9) **nel proprio turno di 10 s** (a R10 l'apertura dura circa 8 s; con 6 s i tentativi dei ripetitori si scontravano e due su tre fallivano) e poi avvia il motore.
- **D** (`armD`): quando ha le sessioni di tutti i ripetitori (o dopo il tempo massimo) passa al gradino del ping-pong e attiva il motore.
Risultati (5000 B, 6 dB, orologi ±5 e ±25 ms): **6 prove su 6 per ogni caso**, dall'OFFER all'oggetto in D: 89 s con 2 ripetitori, 102 s con 3, 151-192 s con 4 (l'apertura dei ripetitori costa 10 s l'uno). Limiti noti: nessun ritentativo del GRUPPO se un ripetitore lo perde (sta fuori e S non lo sa), l'identificativo di sessione dei ripetitori è fisso (0x5200 + posizione), manca il collegamento in `main_mobile.cpp` e nel nodo.
