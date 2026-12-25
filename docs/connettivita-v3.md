# Connettività di VoLoRa V3: Bluetooth, radio, Wi-Fi, reflector, app (stato al 14/12/2026)

Mappa unica di **come comunicano le parti** del sistema, con **che cosa passa su ogni collegamento**, **come si configura** e **che cosa è provato**. Per la logica degli invii (diretto, CQ, via nodo, reflector) vedi [invii-v3-quadro.md](invii-v3-quadro.md); per i frame del Bluetooth [ble-telefono.md](ble-telefono.md); per il reflector [reflector-v3.md](reflector-v3.md) e [reflector-v3-installazione.md](reflector-v3-installazione.md).

```
 telefono (pagina / app Android)
      │  Bluetooth LE (GATT, accoppiamento con codice a 6 cifre)
      ▼
 MOBILE (T3, T-Beam, Heltec) ──── radio LoRa / FSK ────  NODO (T3 + SD)  ──── Wi-Fi ──── Internet
      ▲   R5 voce standard e testi V3                       │  ▲                          │
      │   R10 incontro dei dati                             │  └─ pagina di rete (http)   │ UDP
      │                                                     ▼                            ▼
 altre mobili ◄──────────── radio ───────────────────  altre mobili            REFLECTOR V3 ◄── altri nodi
```

## 1. Telefono ↔ mobile: Bluetooth LE
- **Solo Bluetooth LE.** Il Wi-Fi della scheda mobile e la pagina per iPhone sono stati **tolti il 03/12/2026** ([snellimento-firmware.md](snellimento-firmware.md)); l'iPhone non è supportato. Il registro della scheda, i testi, il Sysop e le impostazioni passano tutti dal Bluetooth.
- **Servizio GATT** `c49a1433-9f1b-4af8-9826-951953e47edb`, quattro caratteristiche: `cmd` (scrittura con risposta), `data_in` (scrittura senza risposta), `evt` (notifica), `data_out` (notifica). MTU: si negozia il massimo; i pezzi dell'oggetto sono di MTU − 3 − 5 byte.
- **Accoppiamento** con **codice a 6 cifre fisso** (si crea la prima volta, si salva nella scheda, `BTCODICE` lo mostra); con il bonding il telefono già abbinato si ricollega da solo.
- **Modello a richiesta:** il **telefono tiene l'oggetto intero** (la mobile non ha SD) e la scheda lo chiede a blocchi da 1 kB (`E_PULL`); in RAM restano 3-8 kB. Se il Bluetooth cade, la radio continua con i blocchi che ha e poi aspetta: **60 s** senza telefono e la sessione è abbandonata. **Senza telefono collegato la scheda non accetta oggetti dalla radio**.
- **Comandi e eventi** (tabelle complete in [ble-telefono.md](ble-telefono.md) «Elenco aggiornato al 14/12/2026»): `C_BEGIN`, `C_CANCEL`, `C_RESUME`, `C_RX_ACK`, `C_POSITION`, `C_TIME`, `C_TEXT_SEND`, `C_CMD` (qualsiasi comando della seriale, compresi `AVVISO` e `VTROVATE`), `C_LOG`, `C_SYSOP_TX`; eventi `E_INFO`, `E_BEGIN_OK`, `E_ERR`, `E_PROGRESS`, `E_DONE`, `E_RX`, `E_DIAG`, `E_PHASE`, `E_PEER`, **`E_RETRY`** (nuovo), `E_RADIO`, `E_TEXT`, `E_TEXT_RX`, `E_CLOCK`, `E_LOG`, `E_CMD`, `E_SYSOP`, `E_SYSOP_RX`.
- **Provato su schede e telefoni veri:** collegamento, accoppiamento, impostazioni e comandi dall'app, invio e ricezione di immagini, avvisi e notifiche (dichiarazione dell'autore, 12-14/12). **Non provato:** durata del collegamento a schermo spento a lungo, più telefoni, E_RETRY.

## 2. Mobile ↔ mobile ↔ nodo: la radio
*Gradini, turni di ascolto, ricerca a calendario e arbitro del nodo: [ascolto-gradini-turni-v3.md](ascolto-gradini-turni-v3.md).*
- **R5** voce standard e **testi V3** (avvisi, risposte SÌ/NO); **R10** incontro dei dati (HELLO); poi i gradini scelti dalla negoziazione (R0-R2 FSK, R3-R14 LoRa). Frequenza liberamente configurabile (`FREQ`, pagina di configurazione): il valore di partenza del firmware è 433,475 MHz, le prove recenti sono a **440,000 MHz** (`docs/regole-radioamatoriali.md`).
- **Una radio sola per scheda:** una mobile in Voce non sente R10, una in Dati non sente R5; per questo ogni invio che vuole raggiungere una destinataria in Voce comincia con un **avviso a R5** ([invii-v3-quadro.md](invii-v3-quadro.md) §3-5).
- **Orologio:** i turni dipendono dall'ora UTC. La mobile la prende dal **GPS**, dal **telefono** (`C_TIME`, sorgente NTP o GPS del telefono) o dai **BEACON** del nodo (a R5 ogni 10 minuti, e a R10 nella finestra riservata ai nodi) ([coordinamento-orario.md](coordinamento-orario.md)). Incertezza dichiarata 50-100 ms.
- **Nominativo, rapporto e posizione** (locatore o GPS assoluta) viaggiano sempre ([regole-radioamatoriali.md](regole-radioamatoriali.md)).

## 3. Nodo ↔ Internet: Wi-Fi
- **Solo il nodo ha il Wi-Fi** (stazione, non punto di accesso). Si configura **una volta**: `WIFI <ssid> <password>` (salvato) o dalla pagina USB `site/configura.html` ([pagina-configurazione-v3.md](pagina-configurazione-v3.md)); le impostazioni stanno in nvs e **non si spostano mai** (`tools/check_partitions.py`).
- **Riconnessione** (`wifi_retry.h`, la stessa logica della v2): dopo 20 s dalla perdita (o dall'avvio) e poi ogni 20 s il nodo richiama `begin()`; ogni 4 tentativi riaccende la radio Wi-Fi; non smette mai. Righe: `[wifi] collegato a …`, `[wifi] PERSO (motivo N)`, `[wifi] ancora giù da N tentativi`. **Wi-Fi e Bluetooth insieme: `WiFi.setSleep(true)`** (con `false` il nodo va in `abort()` a ogni avvio: trovato su scheda l'11/12).
- **Ora:** NTP (`pool.ntp.org`, `time.google.com`, `time.cloudflare.com`) e BEACON alle mobili.
- **Pagina di rete del nodo** (`http://<ip>/` o `http://vl3-iu5hju.local/`, utente `volora`, password di 8 cifre: la riga `[web]` all'avvio o «Mostra» nella pagina USB): impostazioni come la pagina USB, **archivio della SD** (elenco con anteprime, apri, scarica, carica con trascinamento fino a 8 MB in `/caricati/`, ridimensionamento facoltativo, togli, «Invia a …» per provare una consegna), aggiornamento OTA. Regola del server: **nessun percorso può essere prefisso di un altro con lo stesso metodo** (altrimenti `/api/sd` cattura `/api/sd/file`).
- **Provato su schede:** Wi-Fi, NTP, pagina di rete e archivio SD (anteprime, apri, scarica). **Non provato:** caricamento/trascinamento, «Togli», OTA vero.

## 4. Nodo ↔ reflector ↔ altri nodi
- **UDP** verso il reflector (di base `iu5hju.ddns.net:5400`, id del reflector 1000): lo stesso collegamento della v2 (HELLO, sfida, risposta, keepalive, **firma HMAC-SHA256 con contatore**), con in più l'**estensione V3** in HELLO e KEEPALIVE e i frame `REFL_ANNUNCIO`, `REFL_INOLTRO`, `REFL_ESITO`. L'infrastruttura v2 **non si modifica** (patch in `reflector/`).
- **Configurazione:** nel file dei client del reflector una riga `id chiave(32 cifre esadecimali) nominativo`; sul nodo `REFLETTORE <host> <porta> <id> <chiave>` (poi riavvio) o dalle pagine di configurazione; `REFLETTORE STATO` dice Wi-Fi, collegamento (ATTIVO), V3, contatori (firme errate = chiave sbagliata; mandati ma non ricevuti = porta o firewall).
- **Che cosa ci passa:** (1) la **voce** (il nodo ripete in aria quella che arriva e manda su quella sentita: ponte della voce standard V3, CAP_VOICE); (2) gli **oggetti fra nodi** (testo, file piccoli, immagini: protocollo NOBJ dentro `REFL_INOLTRO`, [invii-v3-quadro.md](invii-v3-quadro.md) §7); (3) la **presentazione del nodo** (posizione, frequenza, SSID APRS, testo) per la mappa e la distanza; (4) il **rapporto di qualità** del nodo.
- **Annuncio:** ogni 30 s il nodo dice al reflector **quali stazioni sente** (e se stesso): un oggetto per una destinataria va al nodo che l'ha **sentita negli ultimi 10 minuti**. Dal 14/12 contano anche le mobili in Dati che hanno parlato a R10 o aperto una sessione.
- **Diario:** righe `[rete] …` sulla seriale del nodo a ogni evento dell'inoltro (annuncio con l'elenco, START, esito NON TROVATO, riuscito/fallito, ricevuto con CRC giusto, «consegnato»).
- **Limiti del reflector per nodo:** circa 1200 buste/minuto e 256 kB ogni 10 minuti.
- **Senza Internet** il nodo consegna solo per radio, con i ritentativi a scalare; con NET spento nell'app (opzione 11 dell'OFFER) **non usa mai Internet** per quell'oggetto.
- **Mappa pubblica, versione del 15/12/2026** (Material 3, mockup approvato dall'autore): etichette dei nodi piccole (10 px); **tracce come aprs.fi** (linea spessa fra i punti, un pallino rosso per punto, icona e nominativo all'ultimo; entrano nell'inquadratura); **«segui»**: un tocco sulla stazione (icona o riga dell'elenco) e la mappa resta sulla sua ultima posizione a ogni aggiornamento, anche se chi guarda la sposta, finché non si preme «Smetti di seguire» (banner in alto e scheda in basso con distanza dal nodo, nodo di passaggio e punti della traccia); **schermo sempre acceso** finché la mappa è aperta (chip «Schermo acceso» per spegnerlo, scelta ricordata); chiara e scura. Le tracce si formano ancora **nel browser** (da chi parla e dalle ultime 10 trasmissioni con posizione `recent`; se il reflector manda `tracks: {CALL: [[lat, lon, secondi fa], …]}` la pagina lo usa). **Storia delle posizioni sul reflector (15/12/2026, `reflector/tracce.patch`, `tools/track_store.h`):** ogni trasmissione con posizione valida aggiunge un punto (60 stazioni, 120 punti ciascuna, 6 ore; un punto a meno di 10 m e di un minuto non si aggiunge); `/status.json` della pagina pubblica manda `tracks: {CALL: [[lat, lon, secondi fa], …]}` e la pagina la usa. **Solo in memoria: un riavvio del reflector azzera la storia.** Provata con il reflector C++ compilato e due `vlnode` veri della v2 (`tests/interop/test_reflector_cpp.py`) e in unità (`reflector/tests/test_track_store.cpp`); non sul reflector di casa. Provato sul PC con Playwright (`tests/page/run_mappa_reflector.js`), non sul reflector vero. Vecchia descrizione:
- **Mappa pubblica** del reflector (`reflector/mappa_pubblica.html`): nodi (arancione V3, grigio v2), stazioni che parlano, **tracce** stile aprs.fi (nel browser).
- **Provato sul PC:** collegamento contro il reflector in Python e contro quello C++ con la patch, **due nodi completi** (e due **nodi finti**, `tools/nodo_finto.sh`) che si passano un testo, un file e un'immagine identici (`tests/interop/test_node_net.py`, `test_nodo_finto.py`). **Su schede:** il nodo si collega al reflector («la rete è VERA», annuncio, diario) e il ponte della voce. **Mai provato:** un oggetto fra due nodi veri (IU5HJU/N e il nodo di IU5SEK).

## 4b. I messaggi di testo della chat (22/12/2026)
Dal 22/12/2026 il testo corto della chat (fino a 140 byte UTF-8) viaggia come **messaggio autonomo** (frame MSG 14/15, ACK 14/16) e non come oggetto dati: il telefono manda `C_MSG_SEND 0x23`, la scheda risponde `E_MSG_ID` e poi `E_MSG_STATE` (trasmesso, consegnato, non consegnato), i messaggi in arrivo sono `E_MSG_RX` (`docs/ble-telefono.md`). La mobile in Dati usa la `Station`; in **Voce standard** il messaggio parte comunque (a voce ferma la radio esce a R10/R11 e torna a R5); in Voce diretta no. Dettagli, tempi e cosa e' provato: [messaggi-testo-v3.md](messaggi-testo-v3.md). **Obiettivo futuro:** lo stesso testo anche su **MeshCom** con una spunta ([meshcom-v3.md](meshcom-v3.md) §9): oggi c'e' solo il formato (bit «compatibile MeshCom») e la spunta nell'app, non l'invio sulla rete.

## 5. Il telefono: app Android e pagina
- **Un solo codice** (`site/telefono.html`): nel **browser** (Chrome, Web Bluetooth) e nell'**app Android** (Capacitor; `app/scripts/build-www.js` prepara la pagina; lo strato `app/src/ble-shim.js` dà alla pagina `navigator.bluetooth` sopra il plugin `@capacitor-community/bluetooth-le`). **L'APK è firmato con la chiave del progetto, nel repository** (Play Protect può avvisare; dal 14/12 gli aggiornamenti si installano sopra: vedi `docs/app-android.md`); la CI lo compila e lo pubblica su `https://iu5hju.github.io/VoLoRa-v3/app/VoLoRa-V3.apk`. Solo Android.
- **Cosa fa la pagina da sola:** comprime le immagini (JPEG progressivo a livelli), tiene l'oggetto, mostra le fasi dell'invio, l'**avviso del nodo** (SÌ/NO), il pannello di **reinvio** alla meglio e alla peggio sentita, i ricevuti, la **mappa** con le stazioni e le tracce, il Sysop (chiave nel telefono), le impostazioni della scheda.
- **GPS del telefono:** posizione continua (`watchPosition`, nuovo punto a 25 m o 60 s; se il GPS tace per 30 s si manda l'ultimo punto con la sua età); nell'app un **servizio in primo piano** la mantiene a schermo spento. Priorità al GPS di bordo della scheda.
- **Avvisi:** riquadro fisso in alto, barra di navigazione in basso con numerino, suoni (2 toni per un arrivo, 3 che salgono per un avviso, ripetuti ogni 8 s) e vibrazione; **notifica del sistema** nell'app. L'interrogazione `AVVISO` ogni 3 s non scrive nel registro.
- **Senza Internet** la pagina funziona (compressione, posizione, tutto è nel telefono); le **tessere della mappa** vengono da Internet o dal **pacchetto di zona** scaricato ([mappa-pacchetto-zona.md](mappa-pacchetto-zona.md)).
- **Grafica Material 3** (14/12/2026): ruoli di colore chiari e scuri, barra in alto con il modo Base/Esperto, schede tonali, campi con contorno, pulsanti a pillola, barra di navigazione con icone; stessi id e comportamento. Provata con screenshot a 360-390 px, **non su un telefono vero**.

## 6. Il sito e l'installazione
- **GitHub Pages** (`https://iu5hju.github.io/VoLoRa-v3/`): pagine `index`, `configura` (installazione e configurazione con **ESP Web Tools + Web Serial**, mobile e nodo, un solo riavvio, salvataggio su file), `telefono`, `modi`, firmware, APK. Il sito si pubblica solo se **tutti i job della CI** sono verdi; il job dell'app Android scarica da Maven e a volte riceve 429 o «Could not find»: finché non passa, **i firmware nuovi non sono sul sito**.
- **CI:** compila tutti i firmware (T3, T-Beam SX1262/SX1278, Heltec, nodo), l'APK e il reflector per Debian 12, esegue le prove sul PC (`make -C firmware/v3 test`, simulatori, pagine, interoperabilità su socket UDP) e pubblica.

## 7. Sicurezza e segreti
- **Bluetooth:** accoppiamento con codice a 6 cifre e bonding; nessun «Just Works».
- **Reflector:** firma HMAC-SHA256 con contatore su ogni datagramma, chiave per nodo; il file dei client sta sul server.
- **Pagina di rete del nodo:** autenticazione di base (`volora` + password di 8 cifre).
- **Sysop:** la chiave (16 byte) **sta solo nel telefono**; la scheda non ha chiavi né firme; l'**OTA** del nodo vuole una busta **firmata** con la chiave del sysop del nodo ([ota-nodo-v3.md](ota-nodo-v3.md)).
- Nominativo, rapporto e posizione **non si nascondono mai** (regola del progetto).

## 8. Punti aperti
1. Prova di un oggetto **fra due nodi veri** via reflector (serve una mobile sentita dall'altro nodo, o il nodo finto con una riga nuova nel file dei client).
2. **Presenza** delle mobili in Dati ferme (oggi non annunciate al reflector se non hanno parlato).
3. **Ripresa dei ritentativi** del nodo dopo un riavvio (archivio in RAM).
4. **Servizio in primo piano** per il collegamento Bluetooth a schermo spento (oggi c'è solo per la posizione).
5. **Chiave dell'APK segreta**: oggi l'APK ha una firma stabile (14/12/2026) ma la chiave è nel repository di proposito (`app/signing/`); per una distribuzione aperta va sostituita da una chiave nei segreti del repository.

## La mappa «Internet» dell'app (25/12/2026)
La mappa dell'app in modalita' **Internet** e' la copia della mappa pubblica del reflector: **https://volora.iu5hju.it/mappa** (indirizzo di partenza, modificabile nell'app). L'app legge **`/status.json`** (nodi con frequenza e posizione, stazioni con le tracce, collegamenti in voce diretta) **una volta al minuto circa**, solo con quella mappa scelta e con rete; la lettura e' fatta dalla **parte Android** (la porta pubblica non manda CORS e puo' essere http). Zona e Quadrati mostrano solo cio' che la scheda riceve via radio. Il file con l'indirizzo e' `app-chat/web/mappa-reflector.js` (l'altro file con un indirizzo di rete e' `mappa-osm.js`).

