# App Android di VoLoRa V3 (Bluetooth LE)

> **Nota del 08/12/2026 — la voce V2 è abbandonata nel firmware V3.** I firmware «con la voce» (`mobile_voce_*`) hanno ora tre modi: Voce standard, Voce diretta e Dati; le immagini si mandano in modo Dati; il Sysop che trasmette dalla scheda non c'è più. Vedi [voce-standard-v3.md](voce-standard-v3.md) (voce standard, voce diretta, ripetitore del nodo) e [compatibilita-v2.md](compatibilita-v2.md). Quello che segue, dove parla della voce V2, è **storico**.


> **Aggiornamento 03/12/2026 (snellimento):** Wi-Fi della scheda e pagina per iPhone **tolti**; testi predeterminati nell'**app** (C_TEXT_SEND con il testo); Sysop **nell'app** (firma e verifica nel telefono, `C_SYSOP_TX`/`E_SYSOP_RX`); registro della scheda via Bluetooth (`C_LOG`/`E_LOG`). Dettagli e misure in [snellimento-firmware.md](snellimento-firmware.md). Dove questa pagina parla di Wi-Fi, iPhone, WebSocket o cinque testi nella scheda, vale quanto detto qui.

**Stato (27/11/2026): scritta e compilata dalla CI; mai installata né provata su un telefono.** È uno studio.

## Perché
Chrome permette il Web Bluetooth solo da pagine https, e per le prove la pagina deve stare **dentro la scheda** ("Internet non è affidabile"). Il Wi-Fi della scheda risolve le prove di laboratorio (vedi [firmware-v3.md](firmware-v3.md)); per l'uso vero l'autore preferisce il **Bluetooth** (il telefono resta sulla rete mobile, consuma meno, accoppiamento con codice a 6 cifre). Quindi un'**app** che racchiude la stessa pagina.

## Com'è fatta
- **Guscio che racchiude la pagina** (decisione del 27/11/2026): un'app [Capacitor](https://capacitorjs.com) (WebView di Android) che carica `site/telefono.html` così com'è. La cartella è `app/`.
- Il WebView di Android **non ha** `navigator.bluetooth`: `app/src/ble-shim.js` lo fornisce alla pagina (solo la parte che la pagina usa: `requestDevice` con il filtro sul servizio, `gatt.connect`, caratteristiche, notifiche, scritture con e senza risposta, `gattserverdisconnected`) appoggiandosi al plugin `@capacitor-community/bluetooth-le`. La pagina non sa di essere in un'app. Alla connessione chiede subito l'accoppiamento (la caratteristica è cifrata), così la finestra del codice compare lì e non a metà di una scrittura.
- Lo schermo resta acceso durante un invio (plugin `keep-awake`): un collegamento che cade per 60 s fa fallire l'invio.
- Funziona con il firmware **`mobile_t3`** / **`mobile_tbeam1262`** / **`mobile_tbeam1278`** e con i **sperimentali con la voce V2** (`mobile_voce_*`, [voce-v2-nel-v3.md](voce-v2-nel-v3.md)): il Bluetooth è sempre acceso. **Chi ha l'iPhone non usa l'app**: accende il Wi-Fi della scheda (voce "Wi-Fi" del menu a bordo, o `WIFI ON` sulla seriale) e usa la pagina dentro la scheda ([firmware-v3.md](firmware-v3.md)). Con il Wi-Fi acceso il Bluetooth è spento: per tornare all'app, dalla voce "Wi-Fi" del menu (o `WIFI OFF`).
- La pagina nell'app non ha Internet da usare: la compressione dell'immagine, la posizione (GPS del telefono o locatore) e tutto il resto sono nella pagina e nel telefono.

## Compilazione
`app/` ha `package.json` (dipendenze fissate), `scripts/build-www.js` (prepara `www/` dalla pagina del sito e dallo strato, con esbuild) e `capacitor.config.json`. Il progetto Android **non è nel repository**: lo genera la CI a ogni compilazione (`npx cap add android`, versione dal `git describe`), poi `./gradlew assembleDebug`. Servono Node 22, Java 21 e l'SDK Android (sul runner c'è già).
L'APK esce come artefatto `volora3-apk` e, su `main`, viene pubblicato sul sito: `https://iu5hju.github.io/VoLoRa-v3/app/VoLoRa-V3.apk` (link nella pagina `firmware-v3.html`).

## Installazione sul telefono
> **Aggiornamento 14/12/2026 — «App non installata poiché il pacchetto è in conflitto con un pacchetto esistente».** Causa: la CI compilava con la chiave di prova di Android, che il runner crea **nuova a ogni compilazione**; ogni APK aveva quindi una firma diversa e Android rifiuta un aggiornamento con una firma diversa da quella installata. **Correzione:** da ora l'APK è firmato **sempre con la stessa chiave** (`app/signing/volora-apk.p12`, aggiunta al progetto Android da `app/scripts/patch-android.py`; la chiave e la password sono nel repository **di proposito**, vedi `app/signing/LEGGIMI.txt`). **Una volta sola** l'APK vecchio va **disinstallato** (la firma cambia); dopo, gli aggiornamenti si installano **sopra**, senza disinstallare. **Disinstallando si perdono i dati dell'app** nel telefono: rubrica, tracce, chiave e nominativo del Sysop, impostazioni della pagina (le impostazioni della scheda stanno nella scheda e restano). Prova sul PC: `tests/sim/test_patch_android.py`; **la firma dell'APK vero la verifica la prima compilazione della CI** (fingerprint SHA-256 della chiave: `60:FE:4B:AB:…:E3:2A`).

L'APK è **di debug**, firmato con la chiave del progetto (prima con la chiave di prova di Android): non è sul Play Store e **Play Protect può avvisare**. Si scarica, si apre il file e si consente l'installazione da quella fonte. Al primo avvio: consentire Bluetooth e posizione. Una volta installata funziona senza Internet. **(Fatto il 14/12/2026: vedi sopra.)** Un APK firmato con una chiave propria (stabile fra le versioni, così gli aggiornamenti non chiedono di disinstallare) era da fare.

## Provato
- Sul PC (`tests/page/run_app_shim.js`, 13 controlli): la **pagina vera** con lo strato e un BleClient finto sopra la scheda finta: collegamento, accoppiamento, INFO, testo e file di 4 blocchi identici con CRC, schermo acceso durante l'invio, oggetto ricevuto dalla radio, ricollegamento dopo una caduta.
- **Non provato:** il plugin Bluetooth su un telefono vero, il selettore di Android, la finestra del codice, la dimensione dei pacchetti (MTU), i permessi, la durata del collegamento a schermo spento, l'installazione dell'APK.

## Difetto corretto (27/11/2026): la ricerca non trovava le schede
Prima prova sul telefono: l'app si installava ma la ricerca Bluetooth **non vedeva nessuna scheda**, mentre l'app Bluetooth del telefono le vedeva. Causa: la pagina inizializzava il plugin con `androidNeverForLocation: true` (non chiedere la posizione) ma il manifest non portava `neverForLocation` su `BLUETOOTH_SCAN`; su Android 12+ senza quel flag la ricerca non dà risultati se manca il permesso di posizione, che l'app non chiedeva. Ora `app/scripts/patch-android.py` mette il flag nel manifest e la CI controlla i permessi dell'APK (`aapt2 dump permissions`). La posizione resta dichiarata per il GPS del telefono. Il selettore ha testi in italiano. **Da riprovare sul telefono.**

## Esito delle prove sul telefono (27/11/2026)
Secondo l'autore, con la posizione attivata la ricerca trovava le schede; dopo la correzione dell'MTU (pacchetti secondo l'MTU negoziato, priorità alta) **"adesso funziona"** anche l'invio dell'immagine. Il dettaglio (Android, modello, immagine, tempi) non è registrato; con la posizione **disattivata** l'app **chiede di abilitarla** e poi tutto funziona (verificato dall'autore, 27/11/2026): la posizione resta quindi necessaria sul telefono provato, comunque serva anche al GPS della pagina. Modello e versione di Android non registrati.

## Limiti noti
- **Solo Android.** Su iPhone servirebbe l'ambiente Apple (account, Mac): per ora non c'è.
- Con lo schermo spento o l'app in secondo piano Android può sospendere il WebView e far cadere il collegamento: serve un servizio in primo piano (da fare).
- L'icona è quella predefinita di Capacitor.

## Ora del fix GPS per l'orologio della scheda (1/12/2026)
La scheda usa l'ora UTC per i turni ([firmware-v3.md](firmware-v3.md), orologio). L'app aggiunge un plugin nativo, **`GpsTime`** (`app/android-src/GpsTimePlugin.java`, registrato dalla `MainActivity` di `app/android-src/`): chiede al GPS del telefono un fix (o prende l'ultimo, se ha meno di 2 s) e restituisce `utcMs` (ora UTC del fix) e `ageMs` (età del fix misurata con `SystemClock.elapsedRealtimeNanos()`), così l'ora attuale è `utcMs + ageMs` **senza usare l'orologio di sistema**. La pagina la manda alla scheda con `C_TIME` come sorgente 2. Il permesso di posizione è quello già chiesto dal pulsante GPS. Il progetto Android si genera in CI (`npx cap add android`) e `scripts/patch-android.py` copia i due file Java. **Non provato su un telefono né compilato con l'SDK Android** (la classe è controllata sui tipi con `javac` contro firme di Capacitor 8).


## Collegamento e posizione in un solo passo (04/12/2026)

I due primi passi della pagina (1 Collegamento, 2 Posizione) sono uniti: **appena la scheda è collegata la pagina chiede da sola la posizione al GPS del telefono** (il permesso della posizione, che Android chiede già per il Bluetooth, vale anche per questo) e la manda alla scheda. Se il GPS non c'è o il permesso è negato, sotto il tasto di collegamento resta il campo del **locatore**; il tasto «Riprova col GPS del telefono» ripete la richiesta. Se nel frattempo si è scritto il locatore, un errore del GPS non lo cancella. L'avviso «posizione non nota» della scheda al collegamento non si mostra più (era normale ma inutile). Provato con la scheda finta (`tests/page/run_telefono.js`: GPS consentito → posizione alla scheda senza toccare nulla); **non provato su un telefono vero con l'APK**.


## Schermo acceso finché la scheda è collegata (04/12/2026)

Prima lo schermo del telefono restava acceso solo durante un invio: a collegamento fatto, ma senza un invio in corso, il telefono andava in blocco da solo e con lui l'app (negoziazione e invio a metà, poi il collegamento Bluetooth che scade). Ora **lo schermo resta acceso per tutto il tempo del collegamento** con la scheda (nell'app: il plugin dello schermo acceso; nel browser: Screen Wake Lock, ripreso quando la pagina torna in primo piano) e si libera quando la scheda si scollega. Costo: più batteria del telefono mentre l'app è collegata. Provato con la scheda finta (`tests/page/run_telefono.js`, `run_app_shim.js`); **non provato su un telefono vero**.


## Aggiornamento 14/12/2026: cosa fa l'app oggi (riassunto; il dettaglio dei frame è in [ble-telefono.md](ble-telefono.md), l'insieme delle connessioni in [connettivita-v3.md](connettivita-v3.md))

**La pagina e l'app sono lo stesso codice** (`site/telefono.html`; `app/scripts/build-www.js` toglie solo la barra del sito). Da questa pagina in poi sono cambiate molte cose rispetto alle sezioni sopra, che restano come storia:
- **Posizione continua dal GPS del telefono** (12-13/12): `watchPosition`, nuovo punto a 25 m o 60 s, ultimo punto con la sua età se il GPS tace 30 s; nell'app un **servizio in primo piano** (`app/android-src/PosizioneService.java`, permessi FOREGROUND_SERVICE e FOREGROUND_SERVICE_LOCATION) la mantiene a schermo spento. *Corregge il «servizio in primo piano da fare» di «Limiti noti» per la posizione; per il collegamento Bluetooth a schermo spento resta da fare.* La posizione di bordo della scheda ha la priorità.
- **Mappa con le tracce** delle stazioni (stile aprs.fi, selettore, salvate nel telefono), anche nella mappa pubblica. **Dal 15/12/2026** (come la mappa pubblica): linea spessa con un pallino rosso per punto, icona e nominativo all'ultimo, etichette piccole (10 px) e **«segui»**: toccando l'icona di una stazione la mappa resta sulla sua ultima posizione, a ogni punto nuovo, finché non si preme «Smetti di seguire» (`MappaApp.follow/unfollow`, banner `#mapafollow`). Provato sul PC (`tests/page/run_telefono.js`, `run_tracce.js`), non su telefono vero. del reflector.
- **Avvisi sempre in vista:** riquadro fisso in alto per l'**avviso del nodo** (SÌ/NO) e per l'arrivo di un oggetto, barra di navigazione in basso con numerino sui Ricevuti, **suoni** (2 toni per un arrivo, 3 che salgono per un avviso, ogni 8 s), **vibrazione** e **notifica del sistema** (`GpsTime.notifica`, permesso POST_NOTIFICATIONS). *Le notifiche di ricezione delle immagini funzionano (dichiarazione dell'autore, 14/12/2026).*
- **Invio con avviso:** dal modo Dati un invio diretto a un nominativo o a CQ fa prima un **avviso a R5** (`ERR_ASKING`, poi `ERR_ASK_GO` e il BEGIN rimandato); l'app non deve fare niente di nuovo, lo schema è quello del VIA.
- **Reinvio alla migliore e alla peggiore** (nuovo, `E_RETRY`): a fine CQ di gruppo il pannello «Non hanno ricevuto tutto: X (la meglio sentita) e Y (la peggio sentita)» con «Riprova a X» e «Riprova a Y» (punto-punto, la migliore per prima). Il nodo, per i CQ che ridistribuisce, fa lo stesso **da solo**.
- **Motivo di un fallimento:** il riepilogo di fine invio (`E_DIAG`) è tradotto in italiano nella pagina, compreso il nuovo «CQ di gruppo: nessun partecipante è rimasto fino alla fine».
- **Grafica Material 3:** ruoli di colore chiari e scuri, barra in alto con titolo e modo (Base/Esperto), schede tonali, campi con contorno, pulsanti pieni e a contorno, chip con la spunta, barra di navigazione con icone in pillola (la voce della parte in vista è evidenziata), snackbar per le notifiche. Stessi id, testi e comportamento: tutte le prove della pagina passano (`run_telefono.js`, `run_app_shim.js`, `run_tracce.js`), nessuno scorrimento orizzontale a 360 e 390 px. **Visto solo in screenshot: da guardare su un telefono vero** (barra in basso con la tastiera aperta, pagine lunghe in modo Esperto, testi lunghi nei pulsanti).
- **Aggiornare l'app:** a ogni modifica della pagina la CI ricompila l'APK e lo pubblica sul sito solo se **tutti** i job sono verdi (job Maven dell'app Android: errore noto 429 o «Could not find», si rilancia); l'APK nuovo va **reinstallato sopra** quello vecchio.
