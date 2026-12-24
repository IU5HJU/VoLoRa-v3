# Telefono ↔ scheda via Bluetooth LE: testo, file e immagini (specifica v0.1, 26/11/2026)

> **Aggiornamento 14/12/2026 — elenco completo e attuale di comandi, eventi e codici in fondo, sezione «Elenco aggiornato al 14/12/2026».** Novità dal 12/12: avviso a R5 prima di un invio diretto (anche in modo Dati) con `ERR_ASKING`/`ERR_ASK_GO`, evento `E_RETRY` per il reinvio alla migliore e alla peggiore, comando `AVVISO`, posizione continua dal telefono, avvisi e notifiche, grafica Material 3. La logica degli invii è in [invii-v3-quadro.md](invii-v3-quadro.md), l'insieme delle connessioni in [connettivita-v3.md](connettivita-v3.md).

> **Nota del 08/12/2026 — la voce V2 è abbandonata nel firmware V3.** L'evento E_RADIO (voce V2/dati V3) è ora solo «dati/voce» (il firmware con la voce non lo manda più in modo Voce); il comando `MODO` accetta `DATI`, `VSTD`, `VDIR` e `VOCE` (l'ultima voce usata), e il Sysop (C_SYSOP_TX) risponde «senza voce V2» perché la scheda non trasmette più comandi V2. Vedi [voce-standard-v3.md](voce-standard-v3.md) (voce standard, voce diretta, ripetitore del nodo). La voce V2 costava circa 168 kB di RAM, troppi per la T3 e la T-Beam: vedi [voce-standard-v3.md](voce-standard-v3.md).


> **Aggiornamento 03/12/2026 (snellimento):** Wi-Fi della scheda e pagina per iPhone **tolti**; testi predeterminati nell'**app** (C_TEXT_SEND con il testo); Sysop **nell'app** (firma e verifica nel telefono, `C_SYSOP_TX`/`E_SYSOP_RX`); registro della scheda via Bluetooth (`C_LOG`/`E_LOG`). Dettagli e misure in [snellimento-firmware.md](snellimento-firmware.md). Dove questa pagina parla di Wi-Fi, iPhone, WebSocket o cinque testi nella scheda, vale quanto detto qui.

> **Aggiornamento 27/11/2026 — la pagina deve stare nella scheda.** Chrome permette il Web Bluetooth solo da pagine https; una pagina servita dalla scheda (http) non può usarlo. Per le prove in laboratorio ("Internet non è affidabile") le schede `mobile_*` hanno quindi un **secondo trasporto**: la scheda crea il suo **Wi-Fi** e serve la pagina del telefono da `http://192.168.4.1`, e la pagina parla con la scheda via **WebSocket** (`ws://192.168.4.1/ws`) con **gli stessi comandi ed eventi**, ogni messaggio preceduto da un byte di canale (0 `cmd`, 1 `data_in`, 2 `evt`, 3 `data_out`). Il Bluetooth resta (ambienti `mobile_ble_*`). Evento nuovo, solo ponte collegato alla radio: **`E_DIAG 0x8A`** (obj 2, motivo 1, livelli 1, byte 3, gradino 1, % confermata 1, secondi 2): riepilogo di fine invio con il motivo di un fallimento ([prove-laboratorio-v3.md](prove-laboratorio-v3.md)). Vedi [firmware-v3.md](firmware-v3.md).

> **Aggiornamento del 12/12/2026 — correzione dell'autore:** il firmware con il servizio BLE e la pagina/app del telefono **sono provati su schede vere e telefoni veri**: dalle prime prove del 27/11/2026 (testo da un telefono all'altro attraverso la radio, app Android, immagine dopo la correzione del pacchetto all'MTU: [prove-laboratorio-v3.md](prove-laboratorio-v3.md)) fino all'uso quotidiano dell'app per collegarsi, impostare la scheda e dare i comandi (`CFG`, `MODO`, `VCALL`, `VTROVATE`, ...). Le prove dell'autore sono riferite a voce, senza registro allegato: **non ci sono misure registrate** di latenza delle richieste, perdite della scrittura senza risposta, MTU dei telefoni, consumo. Dove questo documento dice «non provato su schede» per il Bluetooth, vale questa nota.

> **Stato (26/11/2026, storico): specifica e simulatore sul PC. Nessun firmware, nessuna prova su schede o telefoni.** Il simulatore è [`tools/ble_bridge.py`](../tools/ble_bridge.py), le prove sono [`tests/sim/test_ble_bridge.py`](../tests/sim/test_ble_bridge.py). Il tempo di radio è un modello (`protocollo_immagini.estimate_seconds`), non una misura.

**Decisione dell'autore (26/11/2026): BLE** (non Bluetooth classico): funziona con Android e con iPhone e costa meno RAM sull'ESP32.

## 1. Idea
Il telefono è la **tastiera e la fotocamera** del nodo mobile, e **il suo buffer**. La scheda non sa cos'è un'immagine ([protocollo-immagini.md](protocollo-immagini.md), principio 1): trasporta **byte**. Il telefono scrive il testo, sceglie il file, **comprime l'immagine** a pochi kB (livelli, ridimensionamento), **tiene l'oggetto intero** e mostra l'avanzamento.

**Regola dell'autore (26/11/2026): il buffer lo fa il telefono. La microSD è di esclusiva pertinenza dei nodi e dei ripetitori**, perché la configurazione hardware della modalità radio occupa tutti i pin, anche quelli della microSD. Quindi la **scheda mobile non ha la microSD** e ha poca RAM (la T3 non ha PSRAM): non può tenere l'oggetto.

Modello **a richiesta** (pull): la scheda non riceve l'oggetto in blocco, lo **chiede a blocchi da 1 kB** al telefono, quando la radio sta per averne bisogno. Tiene in RAM **al massimo 3 blocchi (3 kB)**: quello in trasmissione e i due successivi, e li libera appena trasmessi. Se la ritrasmissione selettiva ([protocollo-immagini.md](protocollo-immagini.md), principio 4) richiede un blocco già liberato, la scheda lo **richiede di nuovo** al telefono. Così la RAM della scheda non dipende dalla dimensione dell'oggetto (nel simulatore 64 kB passano con 3 kB di RAM), e la scheda non ha bisogno di nessuna memoria di massa.

Il BLE non è il collo di bottiglia: con MTU 23 (il peggiore) la radio a R5 è rimasta ferma ad aspettare il telefono meno dell'1% del tempo; anche a R3 (7 s per 20 kB) con MTU 185 aspetta poco. Se l'MTU è minuscolo e il gradino velocissimo, la radio può attendere un blocco: succede solo ai gradini più veloci.

## 2. Servizio GATT
Un solo servizio, **quattro caratteristiche**:

| Nome | UUID | Proprietà | Verso | Cosa porta |
|---|---|---|---|---|
| servizio | `c49a1433-9f1b-4af8-9826-951953e47edb` | | | |
| `cmd` | `…1434…` | scrittura **con risposta** | telefono → scheda | comandi (HELLO, POSITION, BEGIN, CANCEL, RESUME, RX_ACK) |
| `data_in` | `…1435…` | scrittura **senza risposta** | telefono → scheda | pezzi dell'oggetto da inviare |
| `evt` | `…1436…` | **notifica** | scheda → telefono | eventi (INFO, BEGIN_OK, CREDIT, STAGED, PROGRESS, DONE, ERR, RESUME, RX) |
| `data_out` | `…1437…` | notifica | scheda → telefono | pezzi di un oggetto ricevuto dalla radio |

(Nel simulatore `data_out` viaggia sullo stesso collegamento; gli UUID sono scelti a caso e non registrati.) MTU: si negozia il massimo; il carico utile ATT è **MTU − 3** e i pezzi hanno **5 byte** di intestazione.

**Accoppiamento:** obbligatorio con **codice a 6 cifre mostrato sullo schermo della scheda** (LE Secure Connections, con bonding); niente "Just Works". **Il codice è fisso (08/12/2026):** si crea la prima volta, si salva nella scheda e resta lo stesso a ogni avvio. Prima era nuovo a ogni riavvio, ma con il bonding il telefono già abbinato si ricollega con le chiavi salvate e non rimette il codice: lo schermo ne proponeva uno che non serviva a niente (bug segnalato dall'autore). **`BTCODICE`** mostra il codice, **`BTCODICE NUOVO`** ne crea un altro, cancella gli abbinamenti della scheda e la riavvia: il telefono va poi rimosso dal Bluetooth di Android e riabbinato con il codice nuovo. Non provato su una scheda. La chiave dei comandi SYSOP via radio è un'altra cosa e non passa dal BLE.

## 3. Frame (tutti i numeri in big-endian)
**Comandi** (`cmd`): `C_HELLO 0x01` (versione); `C_POSITION 0x02` (7 byte di posizione come in [mesh-v3.md](mesh-v3.md) 8c: locatore o GPS assoluta); **`C_TIME 0x03` (30/11/2026): ora UTC dal telefono**: millisecondi Unix a 48 bit (6 byte), sorgente (1 = ora di sistema del telefono, NTP o GPS del sistema; 2 = ora del fix GPS letta dall'app; 3 riservata alla scheda), incertezza dichiarata in ms (2 byte, 0 = valore di partenza: 100 ms per la sorgente 1, 50 ms per la 2); 10 byte in tutto; `C_BEGIN 0x10`; `C_CANCEL 0x12` (oggetto 2); `C_RESUME 0x13` (oggetto 2); `C_RX_ACK 0x14` (oggetto 2).

**BEGIN** `0x10`: oggetto (2), tipo (1: **0 testo**, **1 file**, **2 immagine**), dimensione (3), **CRC32 dell'oggetto intero** (4, lo calcola il telefono e la scheda lo passa all'OFFER radio), larghezza (2), altezza (2), numero di livelli (1), fine di ogni livello (3 ciascuno, al massimo 8), destinatario (1 + ASCII, al massimo 12: **dal 30/11/2026 la scheda lo manda in radio** come opzione in HELLO e OFFER; `CQ` = tutti, un nominativo = solo quella stazione risponde), nome del file (1 + UTF-8, al massimo 40), **e, facoltativo dal 06/12/2026, il campo VIA** (1 + ASCII, 1-12 caratteri: il **nodo** a cui si manda l'oggetto, per esempio `IU5HJU/N`). Senza VIA il comando è identico a prima. **Dopo il VIA un byte facoltativo (06/12/2026): `1` = NET spento, SOLO RADIO** (il nodo non usa Internet); senza il byte il nodo può usare anche Internet (NET acceso, di partenza nell'app). Qualsiasi altro valore rende il comando non valido. Con VIA la scheda manda HELLO e OFFER **al nodo** (opzione 5) e mette il destinatario scelto nell'OFFER come **destinatario finale** (opzione 10); in modo Voce la richiesta in voce è per il nodo. Un VIA vuoto o di più di 12 caratteri, o byte in più, rende il comando non valido.

**Dati** (`data_in`): oggetto (2), **offset** (3), byte: **solo in risposta a un `E_PULL`**. La scheda scarta ciò che non ha richiesto, o fuori ordine.

**Eventi** (`evt`): `E_INFO 0x80` (versione, chip, maschera dei gradini, **dimensione del blocco**, tetto, posizione nota, nominativo); `E_BEGIN_OK 0x81` (**tempo stimato di radio** 3 s, gradino 1, blocco 2); `E_ERR 0x82` (codice); **`E_PULL 0x89`** (offset 3, lunghezza 2: "mandami questi byte"); `E_PROGRESS 0x85` (percento, gradino, secondi che mancano); `E_DONE 0x86` (esito 0 consegnato, 1 fallito, 2 annullato); `E_RX 0x87` (oggetto in arrivo dalla radio: tipo, dimensione, CRC, nominativo del mittente); **`E_CLOCK 0x8B`** (30/11/2026, risposta a `C_TIME`, 5 byte: adottata 1/0, sorgente attuale della scheda 0-3, incertezza attuale in ms su 2 byte).

**Errori:** 1 BUSY, 2 TOO_BIG, 4 NO_POSITION, 5 BAD_FRAME, 7 BAD_KIND, 8 UNKNOWN_OBJ, 9 NO_CALL (3 NO_MEMORY e 6 CRC sono riservati: con questo modello non servono).

## 4. Come si invia (telefono → radio)
1. `C_HELLO` → `E_INFO`: il telefono sa chip, gradini e se la scheda conosce la posizione.
2. **Posizione:** se la scheda non ha un GPS proprio, il telefono manda la **sua** posizione (`C_POSITION`, locatore o GPS assoluta). **Senza posizione la scheda rifiuta (NO_POSITION)**: ogni collegamento porta nominativo, rapporto e posizione ([regole-radioamatoriali.md](regole-radioamatoriali.md)).
3. `C_BEGIN` → `E_BEGIN_OK` con il **tempo stimato di radio**: il telefono può mostrare "circa 19 s a R5" e lasciar decidere. Errori subito: troppo grande, occupato, nessuna posizione.
4. La radio parte subito e la scheda manda `E_PULL` per i primi tre blocchi; il telefono risponde con i dati; a ogni blocco trasmesso la scheda chiede il successivo. Se un blocco manca, la radio **aspetta** (non perde la sessione).
5. A fine oggetto: `E_DONE` (consegnato o fallito). Durante la trasmissione, `E_PROGRESS`.
6. **Annullare:** `C_CANCEL`, anche durante la radio: la scheda si ferma e libera la RAM.

**Limiti:** un oggetto alla volta (il secondo riceve BUSY); **testo fino a 1 kB, oggetto fino a 64 kB** (tetto del ponte: lo decide il tempo di radio, non la RAM della scheda).

## 5. Interruzioni
Il BLE si interrompe spesso (telefono in tasca, uscita dal raggio). Alla caduta la scheda butta il blocco a metà e **continua la radio con quelli che ha in cache**, poi **aspetta**. Alla riconnessione il telefono manda `C_RESUME`: la scheda richiede i blocchi che le servono e la trasmissione riprende. **Non si rimanda niente di già trasmesso.** Se il telefono manca per **più di 60 s** con la radio ferma in attesa, la scheda abbandona la sessione; l'esito (consegnato, fallito, annullato) resta registrato e `C_RESUME` lo restituisce: così una notifica `E_DONE` persa nell'interruzione si recupera.

## 6. Ricezione (radio → telefono)
Un oggetto che arriva dalla radio si offre con `E_RX` e passa per `data_out` a pezzi con offset; il telefono controlla il CRC32 e manda `C_RX_ACK`: la scheda libera la copia. **Senza telefono collegato la scheda mobile non accetta oggetti dalla radio** (non ha dove tenerli: niente microSD, poca RAM): chi li manda li ritrasmette quando il telefono c'è. Il "negozio" che tiene gli oggetti per chi non c'è è il lavoro dei **nodi e dei ripetitori**, con la loro microSD.

## 7. Lato telefono: la pagina web (scritta il 26/11/2026)
La pagina è [`site/telefono.html`](../site/telefono.html) (si pubblica con il sito, accanto alla pagina del sysop). **Web Bluetooth: Chrome su Android e su computer; Safari su iPhone non lo supporta** (la pagina lo dice e spegne il pulsante): per l'iPhone servirà un'applicazione, ancora da scrivere.
- **Collegamento:** cerca la scheda per l'UUID del servizio, si abbona a `evt` e `data_out`, manda `HELLO` e mostra chip, nominativo e se la posizione è nota. Se il collegamento cade si **ricollega da solo** (attese 0,3, 1, 2, 4, 8 s) e manda `RESUME` per l'oggetto in corso.
- **Posizione continua (12/12/2026):** il GPS del telefono si segue con `watchPosition`: alla scheda arriva un nuovo POSITION se ci si muove di almeno 25 m o ogni 60 s; la pagina scrive l'ora dell'ultimo aggiornamento. Un locatore scritto a mano resta fisso e ferma il GPS. Se il GPS manca, la scheda tiene l'ultimo punto e la pagina lo dice. Sulla pagina web serve lo schermo acceso (la pagina tiene il wake lock mentre la scheda è collegata); a schermo spento l'**app Android** accende un servizio in primo piano («VoLoRa: posizione attiva», notifica fissa; `app/android-src/PosizioneService.java`, permessi FOREGROUND_SERVICE_LOCATION e POST_NOTIFICATIONS aggiunti da `app/scripts/patch-android.py`; la pagina lo accende con `window.__posServizio(true)` quando parte il GPS e lo spegne quando si ferma).
  **Decisioni dell'autore (12/12/2026):** servizio in primo piano; aggiornamento a 25 m o 60 s; se il GPS tace per 30 s la pagina scrive «ultimo punto di N min fa» (la scheda continua a trasmettere quel punto: il frame non porta l'età); con il GPS di bordo valido (T-Beam) vale quello di bordo, il telefono è di riserva.
  Provato sul PC (pagina, patch del manifest su un manifest d'esempio). **Il servizio Android è compilato solo dalla CI e mai provato su un telefono; in movimento non è provato con una scheda vera.**
- **Posizione:** GPS del telefono (assoluta) oppure locatore a 6 caratteri; la pagina non invia senza posizione se la scheda non ne ha una (la scheda rifiuterebbe comunque).
- **Testo** (fino a 1024 byte), **file** (fino a 64 kB) e **immagine**: l'immagine si ridimensiona e si comprime **nel telefono** fino a stare nel limite scelto (2, 5, 10, 20, 40, 64 kB), provando lati da 320 a 32 pixel e qualità da 0,8 a 0,2.
- **Invio:** `BEGIN` con CRC32, destinatario e nome; poi risponde alle richieste `E_PULL` a pacchetti da **240 byte** e **scende da sola a 100 e a 15 byte** se la scrittura è rifiutata (Web Bluetooth non dice l'MTU). Mostra il **tempo di radio stimato** dato dalla scheda, l'avanzamento in percento, "Consegnato", "Annullato" o l'errore in italiano; ha il pulsante **Annulla**.
- **Ricezione:** testo, immagine o file arrivati dalla radio, con il controllo del CRC32 e `RX_ACK` alla scheda.
- **Immagine a livelli:** la canvas scrive un JPEG normale e la pagina lo trasforma **senza perdite** in **JPEG progressivo a tre livelli** con [`site/jpeg_prog.js`](../site/jpeg_prog.js); il `BEGIN` porta la fine dei tre livelli (in byte, i primi due su confini di pezzo da 16). Dettagli e prove in [immagine-livelli.md](immagine-livelli.md).
- **Notifiche:** con l'MTU minimo (23) una notifica porta al massimo 20 byte, e `E_INFO` ed `E_RX` ne possono richiedere di più (13 o 12 byte più il nominativo): la scheda deve **chiedere un MTU di almeno 64** alla connessione (da verificare sul firmware).

## 8. Cosa è provato (sul PC) e cosa no
**Provato nel simulatore (42 controlli):** codec di tutti i frame; testo e file da 20 kB con MTU 23, 100, 185, 247 arrivano identici in radio **con al massimo 3 kB di RAM sulla scheda**; un oggetto da 64 kB (il tetto) passa con 3 kB; ogni blocco è richiesto una volta sola senza perdite; la radio aspetta il telefono meno del 10% del tempo anche con MTU 23; ritrasmissione selettiva: i blocchi già liberati sono richiesti di nuovo e il telefono rimanda solo quelli; due interruzioni del BLE durante la trasmissione senza riscaricare blocchi già trasmessi; telefono sparito oltre 60 s: la scheda abbandona e libera la RAM, e alla riconnessione il telefono riceve l'esito; annullamento durante la radio; errori (nessuna posizione, troppo grande, occupato, tipo sbagliato, radio fallita); dati non richiesti scartati; ricezione dalla radio con CRC, rifiutata senza telefono; 3000 frame casuali sulla scheda e 2000 sul telefono senza eccezioni.
**Pagina del telefono (59 controlli, `tests/page/run_telefono.js`, Chrome senza Bluetooth vero):** con una **scheda finta in JavaScript** che parla il protocollo (modello del ponte a richiesta con Web Bluetooth simulato): collegamento e INFO, UUID del servizio, posizione da locatore (7 byte), rifiuto senza posizione, testo, file di 5 kB con tre blocchi richiesti, file oltre 64 kB rifiutato dalla pagina, riduzione dei pacchetti a 15 byte quando la scrittura è rifiutata, caduta del collegamento a metà e `RESUME`, annullamento, errore NO_POSITION, ricezione dalla radio con `RX_ACK`, immagine compressa a meno di 5 kB e trasformata in JPEG progressivo con tre livelli nel BEGIN, tema chiaro e scuro, nessuno scorrimento orizzontale a 390 px, avviso senza Web Bluetooth.
**Non provato (stato del 26/11/2026; il Bluetooth vero e il firmware NimBLE sono poi stati provati, vedi la nota in cima; restano senza misura registrata):** il Bluetooth vero (la pagina con un telefono e una scheda), firmware ESP32 (NimBLE), RAM libera con BLE e radio insieme (qui 3 kB di cache più i frame), latenza reale delle richieste sul BLE e quindi quanto aspetta la radio ai gradini veloci, consumo, MTU reale dei telefoni, perdite reali della scrittura senza risposta, pagina web o applicazione sul telefono, accoppiamento con il codice sullo schermo. Il collegamento BLE del simulatore è affidabile e non perde pacchetti salvo nelle interruzioni.

## 9. Da decidere
1. ~~**Telefono**~~ **Deciso il 26/11/2026: pagina web per prima** (Android e computer); l'applicazione nativa, anche per l'iPhone, dopo.
2. **Cache della scheda:** 3 blocchi da 1 kB nel ponte semplice (modello a tempo); **8 blocchi (8 kB) nel ponte collegato alla radio vera** (`live_bridge.h`: una finestra del protocollo vuole fino a 5 blocchi). Da misurare con RAM e latenza reali (blocchi più grandi se il BLE è lento, o più cache).
3. **Più oggetti in coda:** oggi uno solo, il resto lo tiene il telefono.
4. ~~**Ricezione senza telefono collegato**~~ **Deciso il 26/11/2026: un nodo o ripetitore con microSD tiene l'oggetto** per il mobile assente e lo consegna alla riconnessione (servizio "posta"). La scheda mobile resta senza memoria. Da definire: il protocollo di deposito e ritiro fra mobile e nodo, e per quanto tempo si conserva.

## Testi predeterminati (02/12/2026)
Comandi (telefono → scheda): **C_TEXT_SET `0x20`** `[slot 1-5, lunghezza, testo]` (1-150 caratteri ASCII stampabili, senza `{` e `}`; si salva nella scheda), **C_TEXT_GET `0x21`** `[slot 0-5]` (0 = tutti e cinque) e **C_TEXT_SEND `0x22`** `[slot 1-5]` (manda il testo: frame TESTO con nominativo e posizione, due copie a un secondo).
Eventi (scheda → telefono): **E_TEXT `0x8C`** `[slot, esito (1 = ok), lunghezza, testo]` (risposta a SET, GET e SEND; per SEND la lunghezza è 0) e **E_TEXT_RX `0x8D`** `[rssi (con segno), snr (con segno), lunghezza nominativo, nominativo, posizione (7), identificativo, lunghezza, testo]` per un testo arrivato dalla radio.
**Stato della radio (E_RADIO `0x8E`)** `[modo, sotto-modo, occupata]` (4 byte): nel modo Dati la scheda manda modo **3** (voce spenta, radio sui dati V3: la pagina lo usa per sapere che il passaggio `MODO DATI` è finito). Prova: `test_live` e `run_telefono.js`.
**Comandi ed eventi aggiunti il 03/12/2026:** `C_TEXT_SEND 0x22 [lunghezza, testo]` (la scheda manda il testo; sostituisce C_TEXT_SET/GET/SEND dei posti; risposta `E_TEXT 0x8C [esito]`); `C_LOG 0x30` (registro della scheda) con `E_LOG 0x8F [seq, flag (bit 0 = ultimo), byte ≤ 100]`; `C_SYSOP_TX 0x31 [pacchetto V2 firmato]` con `E_SYSOP 0x90 [esito: 1 trasmesso, 0 rifiutato, 2 pacchetto non valido, 3 nominativo diverso, 254 firmware senza voce]` e `E_SYSOP_RX 0x91 [rssi, snr, pacchetto del modo 5]` (le risposte dei ripetitori, da verificare nel telefono). Il WebSocket e i canali 2-3 del Wi-Fi non esistono più.

**Modo Voce / Dati (04/12/2026, firmware con voce):** `E_RADIO` modo **3** = modo Dati (voce spenta); in modo Voce `C_BEGIN` risponde **`ERR_MODE` (10)** (le immagini non ci sono). Il modo si cambia dal menu o con `MODO` sulla seriale (riavvio).

**«Invia» con la scheda in modo Voce (14/12/2026, pagina del telefono e app):** la pagina non si ferma più su `ERR_MODE`. Se ha già letto `mode` ≠ 0 dalle impostazioni (`CFG`), o se `C_BEGIN` risponde `ERR_MODE` (10), la pagina manda `MODO DATI` con `C_CMD` (la scheda si riavvia, il Bluetooth cade), **aspetta il ricollegamento automatico** e l'evento `E_RADIO` modo **3** (Dati) e solo allora rimanda lo stesso `C_BEGIN` (stato dell'invio «modo»; senza il modo Dati entro 90 s l'invio va in errore; «Annulla» in quello stato annulla senza mandare comandi alla scheda). **La scheda resta in modo Dati dopo l'invio**: per tornare alla voce si usa il menu della scheda o il modo nelle impostazioni. Provato sul PC con la scheda finta (`tests/page/run_telefono.js`); **non provato su schede vere**.

**Dialogo prima dei dati:** i motivi `E_DIAG` **102** (il destinatario ha risposto NO) e **103** (nessuna risposta) esistono, ma il dialogo in voce è stato tolto con la voce V2 (08/12/2026) e sarà rifatto con i testi V3 (TESTO 14/12).

La pagina del telefono ha la sezione «2b. Testi predeterminati» (cinque campi con Salva e Invia, lettura alla connessione, ultimo testo ricevuto). **Dal 08/12/2026 la sezione è stata tolta dalla pagina e dall'app** (restano i comandi BLE e il ponte; un testo ricevuto dalla radio compare nel registro della pagina). **MTU:** un E_TEXT_RX può arrivare a circa 175 byte: serve un MTU di almeno 185 (come per i blocchi dell'oggetto). Provato sul PC (`tests/test_live.cpp`, `tests/page/run_telefono.js` con la scheda finta); il collegamento in `main_mobile.cpp` si compila solo in CI.


## E_PEER (0x94): chi è dall'altra parte e dove (07/12/2026)

Serve alla mappa dell'app (`docs/mappa-interattiva.md` §10). `E_PEER 0x94 [ruolo, lunghezza nominativo, nominativo ASCII, posizione 7 byte]`: ruolo 0 = mittente, 1 = destinatario, 2 = nodo; la posizione è quella del frame (byte di stato + latitudine e longitudine a 24 bit).

**Decisione del 07/12/2026 (IU5HJU): la posizione viaggia nella risposta HELLO** (il formato la prevedeva già: flag `F_POS`, 7 byte, stesso blocco dell'OFFER). Chi risponde all'HELLO ci mette la propria posizione; chi invia la legge e la passa al telefono.

**Realizzato nel firmware (non compilato dai test PC per la parte `main_mobile.cpp`, compilato in CI; il ruolo del nodo e E_PEER restano da provare su schede):**
- ruolo 0: la scheda che **riceve** manda E_PEER appena inizia a ricevere, con la posizione del mittente presa dall'OFFER;
- ruolo 1: la scheda che **invia** manda E_PEER quando la risposta all'HELLO porta la posizione del destinatario;
- ruolo 2: come il ruolo 1, ma l'invio passa da un nodo (chi risponde è il nodo). **Il nodo non manda ancora la sua posizione**: il guscio del nodo (`main_nodo.cpp`) non ha ancora un QTH configurato che arrivi alla stazione; quando ci sarà, basta chiamare `Station::setPosition`.

Provato sul PC (`tests/test_send_phase.cpp`, due stazioni simulate): la posizione e il nominativo di chi risponde arrivano al mittente. Limite: con un invio via nodo la posizione del **destinatario finale** non è nota al mittente (risponde il nodo).

## E_PHASE (0x92): le fasi dell'invio (04/12/2026)

La scheda manda al telefono un evento **a ogni passo dell'invio**, così la negoziazione dei modi e il trasferimento si vedono sull'app (elenco sotto la barra di avanzamento) e nel registro della scheda. Solo osservazione: non cambia il protocollo radio.

`E_PHASE 0x92 [fase, gradino in uso, gradino provato (255 = nessuno), ricevute, attese, livello (int8, dBm), risultato (1 = il risultato della prova è arrivato)]` — 8 byte in tutto.

Fasi: 1 HELLO (cerco il destinatario, a R10), 2 misura del livello, 3 cambio di gradino (MODE_SET), 4 prova (PROBE; con «risultato» = 1 le PROBE ricevute su attese), 5 trasferimento, 6 risincronizzazione. **R0-R2 sono FSK**, R3-R14 LoRa: l'app evidenzia i passi sull'FSK. Dalle schede arrivano anche nel registro (`LOG`) come righe `invio: ...` e sull'OLED come due righe (vedi `docs/display-v3.md`).

**Comando e risposta aggiunti il 05/12/2026 (impostazioni dall'app):** `C_CMD 0x32 [lunghezza, testo]` manda alla scheda **una riga di comando come sulla seriale** (`CALL IU5HJU`, `POWER 10`, `FREQ 433.6`, `MODO VOCE3`, `GPS ON`, `LOC JN53ml`, `VFREQ ...`, ecc.: l'elenco è quello della riga «comandi:» che la scheda stampa per un comando sconosciuto); la risposta è **tutto il testo che il comando ha scritto** (le stesse righe della seriale), in `E_CMD 0x93 [seq, flag (bit 0 = ultimo), byte ≤ 100]`, pezzi da 100 byte ogni 40 ms, al massimo 1400 byte (poi «...»). Un comando alla volta (la risposta non ha un numero d'ordine). Il comando `CFG` risponde con **una sola riga leggibile da una macchina**: `CFG call=IU5HJU freq=433.475 power=17 pmin=2 pmax=17 mode=0 gps=0 gpsok=1 loc=- beacon=0 tcxo=0 gap=0 vfreq=… vfreqd=… vshift=… vvol=… vmic=… chip=SX1278 fw=…` (`call=-` = nessun nominativo; `mode` 0 Dati, 1 Voce standard, 2 Voce diretta). Il Bluetooth è cifrato e accoppiato come per il resto. Il cambio di modo (`MODO`) e `CALL` possono riavviare o ricostruire la scheda: il telefono si ricollega da solo e rilegge `CFG`.

## Avvisi sempre in vista, suoni e notifica (14/12/2026)
Richiesta dell'autore dopo le prime prove vere dell'avviso del nodo: nessun suono sulla mobile né sul telefono all'arrivo dell'avviso, e la notifica dell'immagine ricevuta si vedeva solo in cima alla pagina (scrollati in basso non si capiva che era arrivata).
- **Pagina e app:** l'**avviso del nodo** e l'**arrivo di un'immagine, testo o file** sono ora un riquadro **fisso in cima alla finestra** (si vede in qualunque punto della pagina), con «Vedi» che porta ai ricevuti. In fondo c'è una **barra di navigazione fissa** (Scheda · Invia · Ricevuti · Mappa) con un **numerino rosso** sui Ricevuti per quello che non hai ancora visto.
- **Suoni:** la pagina suona due toni all'arrivo e tre toni che salgono per l'avviso (si ripetono ogni 8 s finché non si risponde) e **vibra**. Il browser vuole un gesto dell'utente prima del primo suono: basta aver toccato la pagina (per esempio «Collega la scheda»). Nell'app Android c'è anche una **notifica del sistema** (`GpsTime.notifica`, canale «Avvisi e ricezioni», importanza alta, un tocco riapre l'app; serve il permesso notifiche, già chiesto con gli altri).
- **Scheda:** all'apertura dell'avviso suonano tre toni che salgono (si ripetono ogni 8 s finché non si risponde) e, all'arrivo di un oggetto dalla radio (`E_RX`), due toni; in voce dall'altoparlante della voce, in Dati da quello dei tasti.
- **Provato sul PC:** riquadro fisso (anche scrollati in fondo), barra, notifica e suono richiamati (`tests/page/run_telefono.js`). **Mai su un telefono né su una scheda:** il suono dal browser del telefono, la vibrazione, la notifica nativa Android (`GpsTimePlugin.java`) e i toni sulla scheda li compila o li prova solo la CI/il PC.


## Elenco aggiornato al 14/12/2026 (riferimento: `firmware/v3/src/ble_bridge.h`, `live_bridge.h`)

**Comandi (telefono → scheda, caratteristica `cmd`)**

| Codice | Nome | Contenuto |
|---|---|---|
| `0x01` | `C_HELLO` | versione; risposta `E_INFO` |
| `0x02` | `C_POSITION` | 7 byte: locatore o GPS assoluta |
| `0x03` | `C_TIME` | ora UTC (ms Unix a 48 bit), sorgente (1 sistema, 2 fix GPS del telefono), incertezza |
| `0x10` | `C_BEGIN` | oggetto, tipo (0 testo, 1 file, 2 immagine), dimensione, CRC32, larghezza, altezza, livelli e loro fine, **destinatario** (nominativo o `CQ`), nome del file, **VIA** facoltativo (il nodo), **solo radio** (1 byte facoltativo dopo il VIA: NET spento) |
| `0x12` | `C_CANCEL` | annulla l'invio |
| `0x13` | `C_RESUME` | dopo una caduta del Bluetooth |
| `0x14` | `C_RX_ACK` | oggetto ricevuto controllato |
| `0x22` | `C_TEXT_SEND` | `[lunghezza, testo]`: la scheda manda un testo (frame TESTO, due copie) |
| `0x23` | `C_MSG_SEND` | **22/12/2026, messaggi di testo della chat** (`docs/messaggi-testo-v3.md`): `[flag (bit 0 = modo MeshCom), lunghezza destinatario, destinatario (nominativo o «CQ»), lunghezza testo, testo UTF-8 ≤ 140 byte (MeshCom: ASCII ≤ 150)]`. Risposta `E_MSG_ID` o `E_ERR` (4 senza posizione, 10 scheda in voce, 1 coda piena, 5 non valido). **Solo sul PC, mai su schede; l'app non lo usa ancora** |
| `0x30` | `C_LOG` | chiede il registro della scheda |
| `0x31` | `C_SYSOP_TX` | pacchetto V2 già firmato dal telefono |
| `0x32` | `C_CMD` | una riga di comando **come sulla seriale** (`CFG`, `MODO …`, `POWER …`, `FREQ …`, `VCALL …`, `VTROVATE`, **`AVVISO`**, **`AVVISO SI`**, **`AVVISO NO`**, …); la risposta è il testo scritto dal comando |

**Eventi (scheda → telefono, caratteristica `evt`)**

| Codice | Nome | Contenuto |
|---|---|---|
| `0x80` | `E_INFO` | versione, chip, gradini, blocco, tetto, posizione nota, nominativo |
| `0x81` | `E_BEGIN_OK` | tempo stimato, gradino, blocco |
| `0x82` | `E_ERR` | codice (sotto) |
| `0x85` | `E_PROGRESS` | percento, gradino, secondi che mancano |
| `0x86` | `E_DONE` | 0 consegnato, 1 fallito, 2 annullato |
| `0x87` | `E_RX` | oggetto in arrivo dalla radio (tipo, dimensione, CRC, mittente); **dal 21/12/2026 in coda `[lunghezza destinatario, destinatario]`** dall'OFFER (`CQ` = CQ di gruppo; 0 = non indicato): chi non lo conosce si ferma al nominativo |
| `0x89` | `E_PULL` | «mandami questi byte» (offset 3, lunghezza 2) |
| `0x8A` | `E_DIAG` | riepilogo di fine invio: oggetto, **motivo**, livelli, byte, gradino, % confermata, secondi |
| `0x8B` | `E_CLOCK` | stato dell'orologio della scheda |
| `0x8C` / `0x8D` | `E_TEXT` / `E_TEXT_RX` | esito dell'invio di un testo / testo arrivato dalla radio |
| `0x97` | `E_MSG_RX` | messaggio arrivato: `[rssi, snr, gradino 0=R5 1=R10 2=R11, flag (bit 0 CQ, bit 1 MeshCom), identificativo, lungh. mittente, mittente, lungh. destinatario, destinatario, posizione (7), lungh. testo, testo]` |
| `0x98` | `E_MSG_ID` | `[identificativo]`: messaggio preso in carico |
| `0x99` | `E_MSG_STATE` | `[identificativo, 0 trasmesso / 1 consegnato alla SCHEDA del destinatario (primo ACK) / 2 non consegnato / 3 copia uscita / **4 il TELEFONO del destinatario ha il messaggio (secondo ACK, 25/12/2026)**, gradini sentiti (bit 0 R5, 1 R10, 2 R11) — per il tipo 3 il codice del gradino della copia (0 R5, 1 R10, 2 R11), rssi, snr, tentativi (per il tipo 3 il numero del tentativo)]` (tipo 3 dal 23/12/2026: una notizia per gradino e per tentativo) |
| `0x24` (comando) | `C_MSG_RX_ACK` | **(25/12/2026)** `[identificativo, lunghezza mittente, mittente]`: il telefono ha SALVATO il messaggio arrivato (`E_MSG_RX`); la scheda lo libera. Finche' non arriva, la scheda tiene il messaggio (fino a 6, 30 minuti), lo manda solo **dopo il saluto `C_HELLO`** (l'app si abbona agli eventi prima) e lo rimanda ogni 4 s (8 volte per collegamento). L'app scarta i duplicati (mittente, identificativo, CRC, 30 minuti). |
| `0x9A` | `E_RXSTATE` | **(24/12/2026)** stato della **ricezione** di un oggetto: `[fase, valore, lunghezza mittente, mittente, lunghezza descrizione, descrizione]`. Fase 0 niente, 1 avviso (valore = secondi al «SI» automatico, descrizione «IMG 15KB»), 2 la scheda si riavvia in Dati, 3 pronta e in attesa del mittente, 4 ricevo (valore = percento). Esce a ogni cambiamento e si rimanda dopo `C_HELLO` (il riavvio fa cadere il Bluetooth). |
| `0x9D` | `E_OBJ_PHONE` | **(25/12/2026)** `[crc(4), lunghezza nominativo, nominativo]`: il **telefono del destinatario** ha salvato l'immagine/file con quel CRC32 che gli avevo mandato (la sua scheda ha mandato `OBJ_PHONE 14/17`, 2 copie a R10, quando il telefono ha confermato con `C_RX_ACK`). L'app lo abbina all'oggetto dal nominativo e dal CRC (30 minuti) e mette le due spunte verdi. Non si manda per i CQ di gruppo. |
| `0x9B` | `E_POSTX` | **(25/12/2026)** posizione **realmente trasmessa**: `[tipo 0 beacon R10 / 1 voce R5, forma 0 locatore / 1 GPS, lat int32 BE, lon int32 BE]` (gradi x 1e7). L'app la salva e la mappa disegna solo questi punti. |
| `0x9C` | `E_HEARD` | **(25/12/2026)** stazione **sentita** dalla scheda: `[tipo 0 beacon R10 / 1 voce R5, via 0 diretta / 1 solo copia RELAYED di un nodo, forma, lat, lon, rssi int8, snr int8, gradino, lunghezza nominativo, nominativo]`. Coda di 8, una per giro. |
| `0x8E` | `E_RADIO` | modo della radio (voce, dati) |
| `0x8F` | `E_LOG` | pezzi del registro |
| `0x90` / `0x91` | `E_SYSOP` / `E_SYSOP_RX` | esito dell'invio Sysop / risposta di un ripetitore |
| `0x92` | `E_PHASE` | fasi della negoziazione (8 byte) |
| `0x93` | `E_CMD` | risposta a `C_CMD` (a pezzi) |
| `0x94` | `E_PEER` | ruolo, nominativo e posizione di chi è dall'altra parte |
| **`0x95`** | **`E_RETRY`** | **(14/12/2026)** `[obj(2), n (1-2), per ognuna: lunghezza, nominativo ASCII]`: dopo un **CQ di gruppo**, le stazioni rimaste senza oggetto, **la meglio sentita per prima**, poi la peggio sentita; arriva dopo `E_DIAG` e prima di `E_DONE`. La pagina propone «Riprova a X / Y» e rimanda lo stesso oggetto punto-punto. Mai per un invio punto-punto. |
| **`0x96`** | **`E_ABORT`** | **(16/12/2026)** `[obj(2), motivo, riprova]`: l'altra stazione (il nodo) ha **interrotto l'invio con un ABORT**. Motivo: 1 annullato, 2 occupato, 3 pieno, 4 tipo, 5 troppo grande, 6 voce. Riprova: 0 = mai, 1-254 = secondi, 255 = oltre 254 s. Arriva **prima** dell'`E_DONE` (fallito). La pagina aspetta N s più un margine casuale 0-20 % e rimanda lo stesso invio da capo (si arrende dopo 3 interruzioni o 15 minuti). **Provato sul PC (simulatore e pagina con scheda finta), mai su schede.** |

**Codici di `E_ERR`:** 1 occupata, 2 troppo grande, 4 manca la posizione, 5 frame errato, 7 tipo non valido, 8 oggetto sconosciuto, 9 manca il nominativo, 10 la scheda è in modo Voce, **11 sto chiedendo** (`ERR_ASKING`: avviso in corso), **12 la destinataria ha detto NO** (`ERR_ASK_NO`), **13 nessuna risposta** (`ERR_ASK_TIMEOUT`), **14 via libera: rimanda il BEGIN** (`ERR_ASK_GO`).

**Motivi di `E_DIAG`:** 0 consegnato; 1 nessuna risposta all'HELLO; 2 negoziazione fallita; 3 offerta non accettata; 4 tempo massimo; 5 nessun progresso; 6 collegamento perso e non ritrovato; 7 conferma finale non arrivata; **8 CQ di gruppo senza partecipanti**; 100 telefono sparito (60 s senza dati); 101 annullato; 102 NO alla richiesta in voce; 103 nessuna risposta alla richiesta in voce (102 e 103 solo con la scheda in modo Voce).

**Il giro di un invio con avviso (sempre lo stesso schema, dal 12/12 per il VIA e dal 14/12 per il diretto e il CQ):**
1. il telefono scrive `C_BEGIN`;
2. la scheda, **in modo Dati**, se c'è un VIA chiede al nodo; se non c'è VIA e il destinatario è un nominativo o `CQ` manda l'**avviso a R5** (la radio va a R5 per pochi secondi); risponde `E_ERR 11`;
3. a fine avviso: `E_ERR 14` (via libera: SÌ, CQ dopo i 20 s, o **diretto senza risposta**, che parte lo stesso) **oppure** `E_ERR 12` / `13` (NO, o nessuna risposta del **nodo** nell'invio via nodo; un NO a un diretto dà 12);
4. con `E_ERR 14` **il telefono rimanda lo stesso `C_BEGIN`**, che stavolta passa (la scheda ricorda «avviso fatto» per un solo BEGIN) e risponde `E_BEGIN_OK`;
5. durante l'invio `E_PHASE`, `E_PROGRESS`, `E_PULL`; a fine invio `E_DIAG`, **`E_RETRY` se è un CQ di gruppo con stazioni rimaste fuori**, `E_DONE`.
In modo **Voce** la scheda non fa immagini: `C_BEGIN` fa partire la richiesta in voce (passo 2 senza avviso di gruppo) e, con il SÌ, la scheda **si riavvia in Dati** e il telefono rimanda il BEGIN da lì.

**Avviso in arrivo (la scheda è la destinataria):** il testo del nodo o di una mobile («V3 N>B IMG 9KB A» o un CQ) apre un avviso di 20 s; la scheda suona tre toni che salgono (ripetuti ogni 8 s) e mostra «AVVISO: PTT = SI». Il telefono lo legge con `C_CMD «AVVISO»` (ogni 3 s: risposta `AVVISO NESSUNO` oppure `AVVISO DA <nominativo> <tipo> <n>KB MITTENTE <da> <secondi> s`) e risponde con `AVVISO SI` o `AVVISO NO`; **PTT** vale SÌ. Queste interrogazioni **non** scrivono nel registro della scheda. Con SÌ in modo Voce la scheda manda la risposta a R5 e **si riavvia in Dati**; per un CQ non c'è risposta in aria.

**Stato:** il Bluetooth, l'app e gli avvisi con PTT e dal telefono sono **provati su schede e telefoni veri** (12-14/12/2026, log dell'autore). **Non provati su schede:** `E_RETRY` e il pannello di reinvio, l'avviso diretto con destinataria in Dati e in CQ di gruppo con più ricevitori, la grafica Material 3 su un telefono.

**C_MSG_SEND con il nodo (25/12/2026):** il byte dei flag ha il **bit 1** = «via nodo»; in coda al comando si aggiunge `[lunghezza nodo (1-8), nodo ASCII]`. Il frame MSG porta il bit «via nodo» e il nominativo del nodo; vale anche per i CQ (senza ACK). Lunghezze sbagliate → `ERR_BAD_FRAME`.

**`E_MSG_STATE` tipi 5 e 6 (via nodo, 25/12/2026):** tipo **5** = il NODO ha preso in carico il messaggio (da qui ritenta lui; l'app mostra «al nodo X»); tipo **6** = che cosa il nodo ha saputo dal reflector sul destinatario: il byte «gradini» (v[3]) porta la **fascia**: 1 = destinatario sentito da un nodo da meno di 10 minuti; 2-7 = l'ultimo nodo che l'ha sentita l'ha sentita 10-30 min, 30-60 min, 1-3 ore, 3-6 ore, 6-12 ore, 12-24 ore fa; 14 = non trovata in rete (si prova solo la radio). La fascia viaggia nel **nibble alto del byte «gradini» del MSG_ACK del nodo** (bit 0-2 gradini, bit 3 telefono, bit 4-7 fascia); il reflector la ricava dall'ESITO 3, che porta l'eta' in minuti (11 byte).

