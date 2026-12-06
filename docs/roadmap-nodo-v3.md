# Roadmap del firmware per il nodo V3

**Scopo:** raccogliere le caratteristiche volute dall'autore (IU5HJU) per il **firmware del nodo V3**, da rileggere a ogni sessione sul nodo. **Stato (05/12/2026): elenco delle richieste e primo inquadramento; nessun codice del nodo V3 esiste.** Due elenchi dell'autore nello stesso giorno: il **secondo** (in fondo a Road1-Road4 e Road8-Road9) **precisa** SD, OTA, APRS, pappagallo e Sysop; **Road5 (2,4 GHz) e Road6 (hardware aggiuntivo) vengono dal primo elenco e non sono ritirate**. Il nodo deve restare **compatibile con la v2** (l'infrastruttura v2 non si modifica: [compatibilita-v2.md](compatibilita-v2.md)) e fare quello che chiede il V3. Ruoli, gateway e pappagallo: [configurazione-nodo.md](configurazione-nodo.md); logica mesh e registro delle decisioni: [mesh-v3.md](mesh-v3.md) (sezione 10); reflector: [reflector-v3.md](reflector-v3.md); tre modi della mobile: [voce-v2-nel-v3.md](voce-v2-nel-v3.md). Regole ferme del progetto: nominativo, rapporto e posizione sempre trasmessi; potenza e frequenze secondo [regole-radioamatoriali.md](regole-radioamatoriali.md) (restano solo i limiti tecnici).

Come si legge: **Road1-Road10** sono le richieste dell'autore (05/12/2026); sotto ognuna le domande aperte e una proposta di prima misura. Non c'è ancora nessuna decisione presa oltre alle richieste stesse: le scelte si fanno con domande a scelta multipla.

**Nota sui nomi:** i punti di questa roadmap si chiamano **Road1, Road2, ...** (non R1, R2...) per non confonderli con i **gradini della scala dei modi** (R0-R14) quando si tratta la parte dei modi di trasmissione.

## Decisione di impianto (05/12/2026): un firmware a parte
**Il firmware del nodo sarà un firmware separato e specifico per quel compito**, non un quarto modo del firmware della mobile. La mobile ha tre modi con riavvio (Dati, Voce V2, Voce V3: [voce-v2-nel-v3.md](voce-v2-nel-v3.md)); il nodo ha un **proprio progetto** (ambienti PlatformIO e `main` propri, per esempio `firmware/nodo/`), con il proprio menu, le proprie impostazioni, la propria pagina/app di configurazione e le proprie prove.

Conseguenze da tenere presenti:
- **Si condivide il nucleo, non il guscio.** Il nucleo C++ del V3 (`firmware/v3/src`: frame, protocollo immagini, mesh, sessione, scala dei modi, estimate) è header-only e senza Arduino: lo usano la mobile e il nodo; i gusci (`main_mobile.cpp`, `main_nodo.cpp`) sono separati. Quello che serve a tutti e due va nel nucleo, non nel guscio della mobile.
- **Niente voce locale, niente display di default.** Il nodo non ha PTT, microfono, Codec2 né i tre modi: la RAM della mobile, spesa per la voce V2 e le immagini, qui va a **SD, rete, OTA e archivio** (Road1-Road3). La voce V2 passa da radio e reflector come nel nodo v2.
- **Un solo ruolo per volta, ma più funzioni insieme:** gateway o pappagallo (Road4) cambiano da soli secondo la rete; SD, OTA, APRS e Sysop (Road1, Road2, Road3, Road8) sono sempre presenti. Si evita il riavvio fra modi della mobile.
- **Prove e CI proprie:** ambienti `nodo_*` nella CI accanto a quelli `mobile_voce_*`; prove sul PC con i simulatori esistenti (mesh, ripetitori, pappagallo, elezione).
- **Compatibilità v2 invariata:** il nodo resta un sostituto compatibile del nodo v2 ([compatibilita-v2.md](compatibilita-v2.md)); l'infrastruttura v2 non si modifica.
- **Hardware (Road6):** poiché il firmware è a parte, la scelta fra T3 e hardware più capace (ESP32-S3 con PSRAM, Raspberry) non tocca la mobile: il nucleo si può compilare per più bersagli.

## Richieste

### Road1. SD per immagini, testi e dati
- **Richiesta (precisata):** la **microSD** conserva **immagini, testi e dati** (store-and-forward). Scheda **T3**.
- **Perché serve:** la mobile non ha memoria (il buffer è il telefono); il nodo deve tenere gli oggetti finché il destinatario o la rete non sono raggiungibili, per il **pappagallo** (Road4) e per il ripetitore a gruppo ([mesh-v3.md](mesh-v3.md)).
- **Da sapere:** lo slot microSD della T3 usa **GPIO13/14/15/2** (SPI), che nella mobile sono **I2S della voce e volume**; il nodo non ha la voce V2 della mobile (la voce passa da rete e reflector), ma il **ripetitore a due schede** della v2 usa GPIO2/36 per il collegamento: il conflitto va verificato. Nella v2 e nella mobile la SD non è usata.
- **Da decidere:** formato (file per oggetto con indice, o piccolo database), quota e politica di cancellazione (più vecchio, già consegnato), oggetto intero o solo i livelli già ricevuti, robustezza allo spegnimento (scrittura atomica), usura.
- **Prima misura:** scritture e letture di prova sulla T3 reale (velocità, consumo, pin liberi) con la radio in funzione.

### Road2. Aggiornamento OTA via radio, Bluetooth o Wi-Fi
- **Richiesta (precisata):** aggiornare il firmware **via radio**, **via Bluetooth** o **via Wi-Fi**.
- **Da sapere:** Wi-Fi e Bluetooth sono i canali normali dell'ESP32 (partizioni `ota_0`/`ota_1`: la tabella `huge_app.csv` usata oggi **non ha due partizioni OTA**, serve una tabella diversa e quindi meno flash per il programma). **Via radio** è una funzione nuova: il firmware arriva a pezzi come un oggetto V3 (il protocollo immagini ha già CRC, ripresa e conferma per pezzo), si scrive in una partizione di appoggio e si verifica prima di attivarlo; la SD (Road1) può fare da appoggio. Tempi teorici per circa 1,2 MB: FSK a 150 kbit/s circa 20 minuti, LoRa ai gradini veloci circa un'ora e mezza, ai lenti giorni.
- **Da decidere (sicurezza, essenziale):** **firma del firmware** (chiave del sysop: un nodo non deve accettare codice di chiunque, soprattutto via radio), **ritorno alla versione precedente** se il nuovo non parte, chi può comandare l'aggiornamento (come il Sysop, Road8: comando firmato e contatore), aggiornamento a **gruppi** (un nodo per volta, per non lasciare la rete senza ripetitori), compatibilità fra versioni.
- **Prima misura:** OTA Wi-Fi con partizioni doppie e ritorno indietro su una T3; poi un file grande via radio con la ripresa già esistente.

### Road3. Posizione del nodo su APRS.fi in autonomia, con ritorno in ascolto su VoLoRa
- **Richiesta (precisata):** il nodo **invia da solo la propria posizione su APRS.fi**:
  1. **via Wi-Fi** al server **APRS-IS** quando c'è Internet;
  2. **se non è connesso**, **via APRS su LoRa** oppure **via MeshCom**;
  3. con **cadenza impostabile**;
  4. **poi torna in ascolto su VoLoRa** (la radio ha una sola frequenza alla volta).
- **Stato di partenza:** la v2 ha già provato in aria (11/11/2026) il **cambio dei parametri radio a caldo** (frequenza, SF, banda, CR, sync word, preambolo) per mandare un testo a una rete **MeshCom a 433,175 MHz** e tornare al profilo di prima (`setMeshcom` / `setParams`, [meshcom-testo.md della v2](../third_party/VoLoRa-v2/docs/meshcom-testo.md)). APRS su LoRa si fa allo stesso modo con i **suoi parametri** (in Europa LoRa APRS usa una frequenza e parametri propri, da configurare: sono valori di partenza, non fissi).
- **Dati essenziali, sempre trasmessi:** nominativo del nodo, posizione (locatore o GPS) e un commento breve; nessuna opzione per nasconderli. Il **passcode** di APRS-IS non va nel repository: sta nelle impostazioni del nodo.
- **Da decidere:** simbolo e commento («VoLoRa V3 nodo»), cadenza minima e massima, **scelta del canale** (prima Wi-Fi, poi LoRa APRS, poi MeshCom: ordine e prove di raggiungibilità), **come non perdere voce e dati mentre la radio è fuori frequenza** (finestra breve a cadenza lunga, solo quando il canale VoLoRa è libero, mai durante una trasmissione o una ricezione: i vicini V3 vanno avvisati con un beacon o sanno l'orario), se il nodo **ritrasmette su APRS anche le mobili** che sente, cosa fa **senza nessuna rete** (niente, e ripropone l'ultima posizione).
- **Prima misura:** un pacchetto di posizione da un computer con il nominativo del sysop (APRS-IS), poi una prova in aria su LoRa APRS con il cambio dei parametri e il ritorno.

### Road4. Funzionamento come pappagallo se disconnesso dalla rete
- **Richiesta (precisata):** il nodo lavora come **pappagallo** quando è **disconnesso dalla rete** (Internet assente o reflector non raggiungibile); torna **gateway** quando il collegamento c'è.
- **Stato:** il ruolo e lo schema sono già scritti ([configurazione-nodo.md](configurazione-nodo.md): gateway e pappagallo; ripiego sulla rete mesh se il reflector non c'è, [reflector-v3.md](reflector-v3.md) punto 5); regola del progetto: **Internet non è affidabile**, annunci e voti vanno via radio ([voting-isofrequenza.md](voting-isofrequenza.md)).
- **Da decidere:** come si rileva la perdita (keepalive del reflector, timeout, isteresi per non oscillare), cosa succede ai messaggi **in coda** al passaggio (con la SD di Road1 si conservano), come due nodi vicini si accordano su chi fa il pappagallo, come si segnala sullo schermo e ai vicini.
- **Prima misura:** simulatore della perdita e del ritorno della rete (esiste il simulatore mesh e l'elezione fra due nodi).

### Road5. Gestione della scheda a 2,4 GHz su linea seriale
- **Richiesta:** il nodo gestisce la **scheda a 2,4 GHz** (modulo **Ebyte E28**) su **linea seriale**.
- **Stato:** il modulo è nella scala dei modi ma **spento** fino alle misure ([voce-diretta-portata.md](voce-diretta-portata.md), `tools/ebyte_e28.py` e `tests/sim/test_ebyte_e28.py`: incapsulamento seriale e parametri del modulo provati sul PC); frequenze configurabili **solo nella banda dei radioamatori, 2400-2450 MHz**, sulla griglia del modulo ([regole-radioamatoriali.md](regole-radioamatoriali.md)). Il progetto lo vuole per i collegamenti fra nodi (dorsale) e per le mobili a cortissima distanza.
- **Da decidere:** quale UART (la T3 ha UART libere? i pin sono presi da radio, OLED e SD), velocità e controllo di flusso, come si usa il modulo (dorsale fra due nodi, accesso per le mobili, o tutti e due), come si divide la memoria del nodo tra la radio a 433 MHz e il flusso del 2,4 GHz.
- **Prima misura:** due moduli E28 su seriale con il banco (latenza, buffer, capacità reali: oggi sono tutte stime).

### Road6. Se le risorse della T3 non bastano: hardware aggiuntivo
- **Richiesta:** se la T3 non basta per **memoria, calcolo e pin**, **studiare un nodo con hardware aggiuntivo**: per esempio un **Raspberry Pi**, oppure una **scheda ESP32 con più memoria e potenza** (PSRAM, più core, più flash), con **moduli radio esterni: uno a 433 MHz e uno a 2,4 GHz**.
- **Perché potrebbe servire:** la T3 ha **nessuna PSRAM**, circa 143 KB di RAM libera in modo Dati (la voce V2 da sola ne chiede 168 KB), una sola radio e pochi pin; per SD + OTA con partizioni doppie + APRS + Wi-Fi + 2,4 GHz + store-and-forward è probabile che **non basti**.
- **Opzioni da confrontare** (una bozza, da decidere):
  | | ESP32-S3 (con PSRAM) | Raspberry Pi (Zero 2 W / 4) |
  |---|---|---|
  | RAM | 8 MB PSRAM tipici | 512 MB - 8 GB |
  | Radio 433 MHz | modulo SX1278/SX1262 su SPI, uno o due | stesso modulo su SPI (HAT) con driver |
  | Radio 2,4 GHz | E28 su UART | E28 su UART/USB |
  | Tempo reale della radio | buono (firmware dedicato) | **da verificare** (Linux non è tempo reale: i turni a orologio del protocollo e l'FSK a 4-6 ms per frame vanno provati) |
  | Consumo | basso | più alto |
  | Sviluppo | stesso codice C++ del nucleo | il nucleo C++ gira anche su Linux (si compila già sul PC); radio e SD cambiano |
  | Costo / reperibilità | basso | medio |
- **Domande:** si vuole **un solo apparato** o **due schede** (una radio in tempo reale + un calcolatore che tiene SD, rete e OTA)? Cosa **deve** restare nel firmware radio in tempo reale (frame, turni, negoziazione) e cosa può stare sul calcolatore (archivio, APRS, OTA, pagine)? Le **due radio** (433 e 2,4 GHz) sono sulla stessa scheda o in nodi diversi?
- **Prima misura:** il nucleo V3 (`firmware/v3/src`, header-only, senza Arduino) **si compila già con g++ sul PC**: provarlo su un Raspberry con un modulo SX127x/SX126x, e misurare i tempi del ciclo e del cambio gradino. In parallelo, misurare la T3 reale (memoria libera a pieno carico).

### Road9. Compatibilità con la voce V2 e con i dati V3; cambio di modo e instradamento verso Internet
- **Richiesta (05/12/2026):** il nodo V3 è **compatibile con la voce V2 e con i dati V3**; deve **gestire il cambio di modo** e **instradare verso la rete Internet immagini, testi e dati**.
- **Voce V2:** resta quella della v2, **immutata** (3200, profili e frequenze della v2; l'infrastruttura v2 non si modifica): il nodo si comporta come un **nodo v2** per la voce, il messaggio vocale e il testo, con il gateway verso il reflector v2 quando c'è Internet e il pappagallo quando non c'è ([configurazione-nodo.md](configurazione-nodo.md), tabella dei ruoli v2/V3).
- **Dati V3 sulla stessa radio (cambio di modo):** il nodo ha **una radio** (topologia singola) che ascolta **un profilo alla volta**: la voce V2 e i dati V3 (R10 e gradini) non si ascoltano insieme. La mobile risolve il problema con tre modi e riavvio; **il nodo no, perché non può riavviarsi sotto traffico e non ha RAM da spartire con la voce locale (non ha PTT né Codec2)**: serve un **arbitro della radio a caldo** (nella mobile c'è `radio_arb.h`: voce di base, dati a comando, ritorno alla voce dopo un tempo) e una regola esplicita per **chi ha la precedenza**: una trasmissione di voce in corso non si interrompe; i dati V3 (beacon, POLL, sessioni di immagini) si programmano **nelle pause della voce**; il rientro sulla voce è garantito a tempo. I nodi vicini sanno quando il nodo è sui dati dall'**annuncio (beacon/NODO)** e dagli accordi in voce (testi V2 «V3 A>B ...», [voce-v2-nel-v3.md](voce-v2-nel-v3.md) §6j).
- **Instradamento verso Internet di immagini, testi e dati:** il nodo **inoltra al reflector V3** ([reflector-v3.md](reflector-v3.md): `REFL_ANNUNCIO` ogni minuto con le stazioni che sente, `REFL_INOLTRO` con la busta, `REFL_ESITO`; i limiti per client sono nel punto 10) gli oggetti il cui destinatario **non è sentito in radio** ma è annunciato da un altro nodo, e **trasmette in radio** quelli che arrivano dalla rete per un destinatario che sente. **Senza Internet o reflector** il nodo ripiega sulla **rete mesh** e, da solo, sul **pappagallo** (Road4) con la coda su SD (Road1).
- **Deciso (05/12/2026, tabella sotto):** voce sempre in precedenza, finestre dati brevi a cadenza fissa annunciate nel beacon, sessioni lunghe a pezzi con pause per la voce, seconda radio opzionale. **Numeri fissati (tabella sotto):** finestra 10 s ogni 60 s, sessione a blocchi di 20 s con 5 s di voce, annuncio nel beacon. **Da definire:** il formato dei campi del beacon (topologia doppia: nodo + radio dedicata, [configurazione-nodo.md](configurazione-nodo.md) §2).
- **Prima misura:** il simulatore dell'arbitro con traffico di voce reale e sessioni di immagini; poi due schede, una che parla in V2 e una che manda un'immagine al nodo.

### Road10. Partecipazione all'invio di immagini, dati e testi: diretti a un destinatario e CQ
- **Richiesta (05/12/2026):** **come da specifiche del progetto del protocollo**, il nodo **partecipa all'invio di immagini, dati e testi**, sia **diretti a un singolo destinatario** sia **CQ**.
- **Cosa dicono le specifiche** ([modalita-invio-v3.md](modalita-invio-v3.md), [mesh-v3.md](mesh-v3.md), [protocollo-immagini.md](protocollo-immagini.md), [messaggi-v3.md](messaggi-v3.md)): il destinatario viaggia come opzione in HELLO e OFFER; **punto-punto** (A: risponde solo il destinatario), **CQ di gruppo** (B: risposte a turni dallo slot del nominativo, il mittente ritrasmette l'unione dei pezzi mancanti, un gradino scelto sul ricevitore peggiore), **via nodo o ripetitore** (C: il mobile invia al nodo, il nodo instrada in rete e ritrasmette verso il destinatario finale; secondo nominativo nell'OFFER), il **GRUPPO di ripetitori** (due fasi o ping-pong a turni dall'orologio, nodi ISO) e i testi V3 (frame TESTO 14/12, due copie, scarto della seconda).
- **Ruoli del nodo, secondo il caso:**
  1. **Diretto a un solo destinatario:** il nodo **destinatario** (oggetto per il nodo, per esempio un comando o un archivio), **ripetitore** (il destinatario è altrove: lo ritrasmette nel gruppo o lo inoltra su Internet) o **testimone silenzioso** (non è per lui e non lo ritrasmette).
  2. **CQ:** il nodo **riceve per tutti** e, secondo il ruolo, lo **ripete** (pappagallo, gruppo di ripetitori) e lo **conserva sulla SD** (Road1) per chi non era in ascolto; risponde nello **slot** del suo nominativo con STATUS. In più lo **inoltra a Internet** (Road9) e lo **ritrasmette** dai nodi collegati agli altri nodi.
  3. **Testi:** TESTO (14/12) e testi V2: li ripete e li inoltra come gli altri oggetti.
- **Stato:** il protocollo è **scritto e provato sul PC** (riferimento Python, nucleo C++, simulatori a tre stazioni, CQ di gruppo a turni, gruppo di ripetitori, ping-pong a orologio, linea di stazioni, mobile fra nodi ISO); il **lato nodo** (ripetitore a gruppo, instradamento in rete, risposta a slot al CQ) **non c'è nel firmware**; la mobile è provata su schede vere solo per il punto-punto LoRa fino a Road9-Road11.
- **Da decidere:** quali parti del nucleo C++ si riusano così come sono nel nodo (ricevitore, mittente di gruppo, ripetitore `mesh_group.h`/`pp_engine.h`) e quali servono nuove (instradamento verso il reflector, coda su SD, secondo nominativo); la **consegna ai destinatari assenti** (messaggio che aspetta sulla SD, Road1) e la sua scadenza.
- **Prima misura:** il nucleo del ripetitore e del ricevitore compilato nel guscio del nodo (`nodo_t3`) e provato con le simulazioni esistenti, poi su due-tre schede (mittente, nodo, destinatario).

### Road7. Documentazione e prove
- Ogni funzione si prova **prima sul PC** (simulatori e vettori), poi su schede; il progetto dichiara sempre **cosa è provato su schede vere e cosa no**. Il firmware del nodo non parte da zero: riusa il nucleo del V3 (`firmware/v3/src`), il pappagallo e il gateway della v2 per la compatibilità, e la scala dei modi.

### Road8. Comandi SYSOP via radio, via rete o via Bluetooth con l'app APK
- **Richiesta:** il nodo **accetta i comandi del Sysop** da **tre strade**: **via radio** (come la v2: pacchetto del modo 5), **via rete** (Internet/reflector) e **via Bluetooth** dall'**app Android (APK)**.
- **Stato:** la v2 ha il Sysop via radio con comando **firmato** (HMAC-SHA256 con la chiave del nodo, contatore anti-ripetizione, codici 1-7: stato, spegni, spegni a tempo, riaccendi, riavvia, identifica, potenza). Nella mobile V3 **l'app APK genera e firma il comando e la scheda lo trasmette tale e quale** (`C_SYSOP_TX`, `E_SYSOP_RX`, [ble-telefono.md](ble-telefono.md), `site/sysop.js` provato contro il codice della v2). Per un **nodo** manca il lato ricevente V3 sul Bluetooth (il telefono comanda **il nodo a cui è collegato**, non un altro nodo in aria) e la strada **di rete**.
- **Da decidere:** **un solo formato firmato** per le tre strade (lo stesso della v2, così un nodo v2 non vede differenze); chiave e contatore per ogni strada; **comandi nuovi** del V3 (OTA Road2, ruolo gateway/pappagallo Road4, cadenza APRS Road3, SD Road1: svuota/stato); chi è autorizzato (più sysop con chiavi diverse?); risposta del nodo (stato) per radio, rete e Bluetooth.
- **Prima misura:** comando firmato dal telefono a un nodo T3 via Bluetooth (stesso codice della v2 nel nodo), poi per radio fra due schede.

## Ordine proposto (da confermare)
0. **Creare lo scheletro del firmware del nodo** (`firmware/nodo/`, ambiente e guscio minimi che compilano in CI e usano il nucleo del V3), prima delle funzioni.
1. **Studio delle risorse della T3** (memoria libera con SD + Wi-Fi + radio, pin della SD, UART libera per il 2,4 GHz). Scelta dell'autore: **si parte dalla T3**; se le misure dicono che non basta si passa ad altro hardware (Road6).
2. **Nucleo del nodo: ripetitore e ricevitore del protocollo (Road10), arbitro voce/dati (Road9), SD e pappagallo** (Road1 + Road4): store-and-forward con oggetti V3, diretti e CQ, provato sul PC e poi su due-tre schede.
3. **Sysop via Bluetooth e via radio** (Road8) e **OTA via Wi-Fi e Bluetooth con firma e ritorno indietro** (Road2): la parte sicura prima, con la stessa firma; l'**OTA via radio** dopo, con il protocollo degli oggetti.
4. **Instradamento verso il reflector V3** (Road9): dopo il nucleo del nodo; il reflector in C++ (patch sulla v2) esiste già e si prova con il nodo.
5. **Posizione su APRS** (Road3): prima APRS-IS via Wi-Fi (piccolo, indipendente), poi LoRa APRS e MeshCom con il cambio di parametri e il ritorno su VoLoRa.
6. **2,4 GHz su seriale** (Road5): dopo le misure del modulo.

## Decisioni dell'autore (domande a scelta multipla, 05/12/2026)
| Punto | Scelta |
|---|---|
| **Hardware (Road6)** | **T3 sola, poi si vede**: si parte dalla T3 con SD e si misura la memoria libera con Wi-Fi, OTA e radio; se non basta, altro hardware (il nucleo resta lo stesso) |
| **SD (Road1)** | **oggetti interi, con scadenza**: un file per oggetto con indice; si cancella il più vecchio già consegnato o scaduto (scadenza di partenza circa 7 giorni, da impostare) |
| **Firma OTA (Road2)** | **una chiave del sysop**: un firmware vale solo se firmato; ritorno alla versione precedente se il nuovo non parte; un nodo per volta |
| **Canali APRS (Road3)** | **Wi-Fi, poi LoRa APRS, poi MeshCom**, a cadenza impostabile, poi ritorno su VoLoRa; la finestra fuori frequenza solo a canale libero |
| **Sysop (Road8)** | **un solo formato firmato, tre strade** (radio, rete, Bluetooth con l'app APK): lo stesso comando firmato della v2 (HMAC, contatore); il nodo non distingue la strada |
| **APRS delle mobili (Road3)** | **sì, il nodo ritrasmette su APRS le mobili che sente**, con nominativo e posizione (già nei frame V3): il nodo fa da iGate |
| **Messaggi in coda al pappagallo (Road4)** | **si conservano sulla SD e si ritrasmettono** finché non sono consegnati o scaduti; al ritorno della rete il nodo, tornato gateway, li inoltra |
| **2,4 GHz (Road5)** | **dorsale fra nodi e accesso per le mobili a cortissima distanza**: il nodo ascolta anche le mobili con il modulo a 2,4 GHz (richiede il modulo sulle mobili); frequenze nella banda dei radioamatori, 2400-2450 MHz |
| **Cadenza dell'iGate (Road3)** | **a ogni over se la mobile è in movimento, ogni 10 minuti se è ferma** (da definire: «in movimento» = posizione cambiata di più di una soglia, di partenza 50 m, fra due over; tetto complessivo per nodo da fissare) |
| **SD piena (Road1)** | **si cancella il più vecchio già consegnato, poi il più vecchio**, scrivendolo nel registro |
| **Sysop (Road8)** | **una chiave per nodo; i sette comandi della v2 più quelli del nodo** (aggiornamento OTA, ruolo gateway/pappagallo, cadenza APRS, stato della SD) |
| **Prossimo passo** | **scheletro del firmware del nodo e misure della T3**: fatto il 05/12/2026 come `nodo_t3` (`firmware/v3/src/main_nodo.cpp`, stessa cartella del progetto PlatformIO ma ambiente e guscio propri; compila in CI, installabile dalla pagina del firmware; mai eseguito su una scheda) |
| **Arbitro: precedenza (Road9)** | **sempre la voce**: una voce V2 in corso non si interrompe mai; i dati V3 (beacon, POLL, sessioni di immagini) aspettano la fine della voce e poi partono; il mittente rifà una richiesta persa |
| **Arbitro: finestre dati (Road9)** | **finestre brevi a cadenza fissa** (di partenza circa 2 s ogni 30 s quando la voce è libera), **annunciate nel beacon del nodo** così i vicini sanno quando parlargli; il resto del tempo la radio ascolta la voce |
| **Arbitro: sessioni lunghe (Road9)** | **a pezzi con pause per la voce**: la sessione di immagini si spezza in finestre; fra una e l'altra il nodo torna in ascolto sulla voce per qualche secondo (l'invio dura di più, la voce non è mai ignorata a lungo) |
| **Seconda radio (Road9)** | **opzionale, per i nodi con molto traffico**: il nodo funziona con una radio sola; il sysop può aggiungere una seconda scheda dedicata ai dati V3 (topologia doppia) dove il traffico lo giustifica |
| **Finestre dati: numeri (Road9)** | **durata 10 s, cadenza 60 s** quando la voce è libera (circa il 17 % del tempo ai dati; attesa massima 60 s, media 30 s). I 2 s di partenza non bastavano: a R10 un HELLO dura 2,0 s e la risposta 1,7 s, e l'incontro con la scelta del gradino richiede circa 8 s |
| **Pause per la voce dentro una sessione (Road9)** | **20 s di dati, poi 5 s di ascolto della voce** (80 % dati, 20 % voce); una voce che comincia aspetta al massimo 20 s e non si interrompe mai |
| **Annuncio nel beacon (Road9)** | il **beacon del nodo** (che già porta l'ora) aggiunge **«finestra fra N secondi» e la durata**: la mobile sa quando chiamare senza ritentare l'HELLO ogni 5 s |
| **Formato dell'annuncio (Road9)** | **nel BEACON con l'ora, 2 byte in più**: il BEACON da 16 byte diventa da **18**; dopo i salti (byte 15) un byte **«secondi alla prossima finestra»** (0-254, secondi interi; **255 = dati sempre aperti**, per il nodo con la seconda radio) e un byte **«durata della finestra in secondi»** (di partenza 10; il nodo può allungarla durante una sessione, per esempio 20). Il decodificatore attuale (7 o 16 byte) va esteso ad accettare anche 18: oggi nessuna stazione V3 esiste fuori dalle schede di prova |
| **Beacon perso o annuncio scaduto (Road9)** | la mobile **fa il conto dall'ultimo beacon** (se è recente, meno di tre cadenze, calcola da sola la prossima finestra); **oltre torna al comportamento di oggi**: HELLO ogni 5 s fino a trovare il nodo |
| **Regola del silenzio (Road9)** | **la finestra dati si apre solo dopo 30 s senza voce** (scelta dell'autore, 06/12/2026: **5 s sono troppo pochi, un QSO ha pause naturali fra un passaggio e l'altro**). Simulazione con pause di 3-25 s: a cadenza fissa si perde il 9-10 % della voce, con 5 s di silenzio il 10-11 % (nessun vantaggio), **con 30 s il 2,5-3,3 %**. Costo: con molta voce alcune finestre si saltano (6 % a 6 over/ora, 17 % a 20, 36 % a 60) e lo slittamento massimo sale a 60 s |

**Conseguenze da trattare (aperte):**
- **iGate delle mobili (Road3):** il nodo manda su APRS-IS posizione e nominativo di ogni mobile sentita: servono una cadenza per mobile (non più di un pacchetto ogni alcuni minuti per nominativo), un limite complessivo e la regola per i nominativi con suffisso; è la scelta dell'autore e va resa impostabile (acceso/spento per nodo). Senza Internet, lo stesso invio su LoRa APRS esce dal canale VoLoRa e va bilanciato con la finestra fuori frequenza.
- **2,4 GHz per le mobili (Road5):** il modulo sulla mobile non esiste ancora nel firmware (spento fino alle misure): il firmware della mobile dovrà avere un terzo canale radio; la scala dei modi ha già i posti G.711 e 2,4 GHz.
- **SD e OTA (Road1, Road2):** la SD serve anche da appoggio per il firmware ricevuto via radio prima della verifica della firma.

## Punti ancora aperti
0. **Arbitro (Road9):** *fatto sul PC il 05/12-06/12/2026* l'estensione del BEACON a 18 byte, il **conto della finestra lato mobile** (`node_window.h`) e il **simulatore dell'arbitro** (`tools/sim_arbitro.py`, `tests/sim/test_arbitro.py`). **Risultati** (6 ore simulate, over di voce di 3-15 s; **modello semplificato, nessuna misura su schede**):
   - **Finestre a cadenza fissa (10 s ogni 60 s):** il nodo non interrompe mai una voce (i dati non cominciano mai dentro un over), ma **perde circa il 14 % della voce** (è il tempo che la radio passa sui dati: 16,7 %); a 20 over/ora il 14 % delle finestre slitta (massimo circa 16 s). A cadenza 30 s si perde il 28 %, a 120 s il 7 %.
   - **Regola del silenzio (deciso dall'autore: 30 s, non 5):** con le pause naturali di un QSO di 3-25 s fra un passaggio e l'altro, **5 s di silenzio non servono** (10,7 % di voce persa contro 9,3 % a cadenza fissa: il modello con pause di 1-4 s dava un risultato troppo ottimista); **con 30 s la voce persa scende al 2,5-3,3 %**. Prezzo: con molta voce alcune finestre si saltano (slittamento massimo 60 s, poi la finestra si salta) e il tempo ai dati scende dal 16,7 % al 10-16 %.
   - **Sessione di immagini da 120 s di radio** (voce a 20 over/ora): dura circa **162 s** (158 s senza voce), la voce persa è lo 0,4 %; con 30 s di dati + 10 s di voce 171 s, con 10 s + 5 s 196 s: la regola decisa (20 s + 5 s) è la più rapida.
   - **Costo vero:** il peso è nelle **finestre periodiche**, non nelle sessioni (0,4 % di voce persa in una sessione). La regola del silenzio di 30 s lo riduce al 3 %.
   - **Conseguenza per l'annuncio (da risolvere):** con il silenzio di 30 s la finestra **non si può annunciare con certezza in anticipo** (dipende dal silenzio che verrà). L'annuncio «finestra fra N s» del BEACON da 18 byte vale come **previsione**: il nodo manda il beacon quando il silenzio ha già raggiunto circa 25 s (N = 5) e apre la finestra solo se il silenzio continua; se arriva una voce la finestra salta e la mobile, scaduto N, ritenta alla finestra successiva (o ricomincia a chiamare come oggi). Va fissato con una domanda.
   **Da fare:** il lato nodo (l'arbitro vero che apre e chiude le finestre e manda il beacon), l'annuncio con il silenzio (punto sopra), l'uso di `node_window.h` nella ricerca della mobile al posto dell'HELLO ogni 5 s, e la misura reale del traffico di voce di un nodo per sostituire il modello casuale (pause di un QSO, durata degli over).
1. Soglia di «in movimento» e tetto complessivo dell'iGate; simbolo e commento APRS del nodo; cadenza della posizione del nodo.
2. Scadenza degli oggetti sulla SD (7 giorni di partenza) e quota massima.
3. Formato e codici dei comandi nuovi del Sysop del nodo.
4. Come si accorda il 2,4 GHz delle mobili con la dorsale (canale, turni) e quando si farà il modulo sulla mobile.
5. Dopo le misure della T3: scelta della tabella delle partizioni (OTA) e ordine dei passi successivi (SD e pappagallo, Sysop e OTA, APRS, 2,4 GHz).
