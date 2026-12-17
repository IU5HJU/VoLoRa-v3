# L'aggiornamento OTA del firmware del nodo (struttura)

**Stato (11/12/2026): la struttura è scritta e provata sul PC e il trasporto Wi-Fi è collegato al firmware del nodo (compila in CI); niente è stato provato su schede.** Questo documento fissa come funziona l'aggiornamento, che cosa è già deciso (da `roadmap-nodo-v3.md`, Road2 e Road8), che cosa è scritto e che cosa resta da decidere e da fare. Il nodo è in altura e nessuno ci mette le mani: **un aggiornamento che non parte non deve mai lasciare la rete senza ripetitore.** Da questa idea vengono tutte le regole.

## 1. Il percorso, in sei passi
```
  trasporto            appoggio                 verifica               applicazione            conferma
 (Wi-Fi, Bluetooth, → /ota/staging.bin (SD) → CRC, SHA-256, firma, → partizione ota_0/ota_1 → il nuovo si conferma
  radio, FSK, SD)      a pezzi da 256 byte      scheda, ruolo,          libera, riletta,         dopo 3 minuti sani,
  ripresa possibile    mappa dei pezzi          versione                prossimo avvio           altrimenti si torna
                                                                                                 al vecchio
```
1. **Trasporto.** Il firmware arriva a pezzi: dal Wi-Fi (la pagina del nodo o un comando), dal Bluetooth (l'app), via radio come oggetto V3 (il protocollo ha già CRC, ripresa e conferma per pezzo) o dalla SD. **Il trasporto non conta: dopo il passo 2 tutte le strade sono uguali.**
2. **Appoggio.** I pezzi si scrivono sul file riservato della SD (`/ota/staging.bin`, 4 MB, `sd_layout.h`) senza toccare la memoria del programma. Una mappa dei pezzi permette di riprendere dopo un'interruzione o un riavvio.
3. **Verifica.** Quando non manca nessun pezzo si controlla tutto (§3). Solo ora l'appoggio vale come «immagine pronta».
4. **Applicazione.** Su comando del sysop (codice 8 AGGIORNA, firmato) e **mai con una voce in corso**, l'immagine si copia nella partizione OTA libera, si rilegge, si controlla di nuovo e **solo alla fine** si imposta il prossimo avvio.
5. **Prova.** Il nodo riparte nel firmware nuovo, che è «in prova»: un registro in NVS conta gli avvii.
6. **Conferma o ritorno indietro.** Se il firmware nuovo sta bene (radio viva, anello principale che gira, almeno 3 minuti) si conferma. Se si pianta e si riavvia senza confermarsi, **al quarto avvio si torna alla partizione di prima**, che era rimasta intatta, e la versione cattiva si segna per non reinstallarla da sola.

## 2. Che cosa è già deciso
- **Partizioni:** il nodo usa `min_spiffs.csv`: due slot `ota_0` e `ota_1` da 1 966 080 byte (il programma pesa circa 1,1 MB). *(roadmap Road2, 07/12/2026)*
- **Appoggio sulla SD:** 4 MB riservati, mai usati per gli oggetti. *(Road1/Road2, 06/12/2026)*
- **Firma:** un firmware vale solo se firmato con la **chiave del sysop del nodo** (la stessa dei comandi firmati: una chiave per nodo). *(Road2, Road8)*
- **Comando:** codice **8 AGGIORNA** del Sysop, parametro = versione (`node_sysop.h`, già scritto e provato sul PC): attiva l'immagine dell'appoggio se la SD c'è, l'area è pronta, l'immagine è valida e della versione chiesta.
- **Un nodo per volta**, per non lasciare la rete senza ripetitori (si fa dal sysop, non dal nodo).
- **Ritorno indietro** se il nuovo non parte. *(Road2)*

## 3. La busta del firmware (`ota_image.h`, `tools/ota_image.py`)
Intestazione di **96 byte** + il programma (il `.bin` dell'ESP32 così com'è). Campi: formato, **scheda**, **ruolo** (nodo o mobile), flag «firmata», **versione**, **versione minima da cui si può passare** (compatibilità), lunghezza, CRC-32, etichetta di compilazione (8 caratteri), **SHA-256** del programma e **HMAC-SHA256** dei primi 64 byte. Tutto big-endian; il formato esatto è nell'intestazione di `ota_image.h`.

**Perché la firma copre lo SHA-256 e non il CRC:** un CRC si falsifica (basta aggiungere 4 byte al programma per avere il CRC voluto), uno SHA-256 no. Il CRC serve a scoprire i pezzi rovinati, lo SHA-256 e la firma a fidarsi di chi l'ha fatto.

**Cosa controlla il nodo prima di accettare** (`checkHeader` appena arriva il primo pezzo, poi `verify` a immagine completa): è per la **sua scheda** e per il **suo ruolo** (un nodo rifiuta il firmware di una mobile); **non è più grande dello slot**; è **firmata** e la firma torna con la sua chiave (di base un nodo accetta solo firmware firmato); la versione è **più nuova** di quella in funzione (si scende solo a mano con `allowDowngrade`) e **non è una versione già tornata indietro**; la versione in funzione è almeno la **minima** richiesta; CRC e SHA-256 del programma tornano; il primo byte è quello di un'immagine ESP32 (0xE9). **Il primo pezzo che non va fa rifiutare tutto subito**: via radio sarebbero ore di trasmissione sprecate.

La verifica è **a blocchi** (512 byte): un firmware da oltre 1 MB non sta in RAM. Per questo c'è `sha256_stream.h` (la libreria della v2 ha solo lo SHA-256 «tutto in una volta», e la v2 non si modifica).

## 4. L'appoggio con la ripresa (`ota_stage.h`)
I pezzi sono da **256 byte** (l'ultimo è il resto), si ricevono **in qualunque ordine** e i doppioni si ignorano. Una **mappa dei pezzi** (circa 1 KB) si salva in `/ota/stato` con il suo CRC: dopo un riavvio `loadMeta` la ricarica, controlla che l'intestazione che sta davvero nell'appoggio sia quella della mappa e sia ancora accettabile, e la ricezione riprende dal primo pezzo che manca (`nextMissing`, da usare nella richiesta di ripresa del trasporto). L'interfaccia `Storage` nasconde la SD (o la RAM nelle prove).

## 5. L'applicazione e il ritorno indietro (`ota_boot.h`)
- **`apply`**: verifica l'immagine; `PartitionOps::begin` sceglie la partizione OTA libera (mai quella in funzione); copia a blocchi; `end` (il controllo del sistema, `esp_ota_end`); **rilegge la partizione e rifà CRC e SHA-256**; solo allora `setBoot`. **In qualunque errore il prossimo avvio resta quello di prima e il registro non cambia** (provati sul PC: nessuna partizione, scrittura fallita a metà, controllo del sistema fallito, partizione riletta diversa, impostazione dell'avvio fallita).
- **Il registro d'avvio** (16 byte in NVS, con CRC): stato (normale, in prova, tornato indietro), avvii in prova, versione di prima e nuova, versione cattiva, partizioni. `onBoot` si chiama **all'inizio di ogni avvio**: un firmware in prova conta i suoi avvii e al quarto dice «torna indietro».
- **Conferma** (`healthy`): radio viva, anello principale vivo, almeno **180 s** di funzionamento. Un firmware che si pianta dopo un minuto non si conferma.
- **Perché il ritorno indietro è a software:** il bootloader precompilato di Arduino-ESP32 non ha il rollback automatico dell'ESP-IDF. Il vecchio programma resta intatto nell'altra partizione finché il nuovo non è confermato.
- **Mai con una voce in corso** (`canApplyNow`).

## 6. Che cosa c'è, che cosa manca
| Pezzo | Dove | Stato |
|---|---|---|
| SHA-256 a blocchi, CRC-32 | `sha256_stream.h` | **fatto, provato sul PC** contro la v2 e Python |
| Busta, verifica, regole | `ota_image.h`, `tools/ota_image.py`, `tests/vettori/ota.txt` | **fatto, provato sul PC** (30 buste e 180 verifiche generate dal riferimento Python, byte per byte) |
| Appoggio con ripresa | `ota_stage.h` | **fatto, provato sul PC** con una memoria finta |
| Applicazione, registro, ritorno indietro | `ota_boot.h` | **fatto, provato sul PC** con una partizione finta e tutti i guasti |
| Prove | `tests/test_ota.cpp` (423 controlli), `tests/sim/test_ota_image.py` | passano |
| **Colla con la scheda** | `ota_esp.h` (SD come appoggio, partizioni con `esp_ota_*`, registro in NVS, chiave) | **scritta, compila in CI, mai eseguita**: la sintassi è controllata sul PC con le intestazioni dell'ESP32 finte |
| Boot guard e conferma | `main_nodo.cpp`: `otaMgr.boot()` all'inizio di ogni avvio, `otaTick()` nel ciclo (conferma dopo 180 s con la radio viva) | **scritto, mai eseguito** |
| Versione numerica | `-DVL3_FW_BUILD=<numero di compilazione della CI>`; `build.json` (build, commit) accanto al `.bin` sul sito | **fatto** (decisione dell'11/12/2026) |
| Chiave del sysop sul nodo | comando `SYSOPKEY`, campo nelle due pagine, file di salvataggio | **fatto, provato sul PC** (pagine e validazione) |
| Trasporto Wi-Fi | pagina del nodo sulla rete di casa: sezione «Aggiornamento del firmware», `/api/ota/*` | **fatto, la pagina è provata sul PC con un nodo finto**; il nodo vero non è mai stato provato |
| Comando 8 AGGIORNA nel guscio | `node_shell.h`, `node_sysop.h` (`stagedValid`, `stagedVersion` dall'appoggio) | **da collegare** (serve per l'aggiornamento via radio e dal Sysop) |
| Trasporto Bluetooth | app/pagina del telefono | **da fare** |
| Trasporto via radio | oggetto V3 di tipo «firmware» (il protocollo ha CRC e ripresa) | **da fare, per ultimo** |
| Firma della busta nel browser | la pagina potrebbe firmare con WebCrypto (HMAC-SHA256) il `.bin` del sito con la chiave digitata, senza passare dal PC | **da fare** (oggi: `tools/ota_image.py pack ... --key`) |
| Provare su una scheda vera | Wi-Fi con partizioni doppie e ritorno indietro su una T3 (Road2, «prima misura») | **da fare** |

### Come si aggiorna un nodo oggi (via Wi-Fi, quando il firmware è sulla scheda)
1. **Una volta sola:** il nodo ha la SD con l'area OTA pronta (si prepara da sola al primo avvio) e la **chiave del sysop** (`SYSOPKEY <32 cifre>` o il campo nella pagina; stessa chiave per firmare la busta).
2. Dal sito: scarica `firmware-v3/nodo_t3/firmware.bin` e `build.json` (numero di compilazione e commit).
3. Sul PC: `python3 tools/ota_image.py pack firmware.bin nodo.vl3f --version <build> --tag <commit> --key <chiave del nodo>` (`--min-from N` se serve una versione minima di partenza).
4. Pagina del nodo (`http://<indirizzo>/`, utente `volora`), sezione **Aggiornamento del firmware**: scegli il file, **Carica e verifica** (pezzi da 4096 byte; il nodo rifiuta al primo pezzo una busta non sua), poi **Installa e riavvia**.
5. Il nodo riparte **in prova**; la pagina lo dice. Dopo 3 minuti sani si conferma da solo; se non parte, torna alla versione di prima.

### Le richieste della pagina (tutte con la password della pagina del nodo)
`GET /api/ota` stato; `POST /api/ota/pezzo?off=N` (corpo: fino a 4096 byte, multipli di 256 tranne l'ultimo); `POST /api/ota/verifica`; `POST /api/ota/applica`; `POST /api/ota/annulla`. La verifica (lettura dell'appoggio) e l'applicazione si fanno nel ciclo principale, non nel gestore web (che ha un cane da guardia di pochi secondi). Sulla seriale: `OTA` (stato), `OTA ANNULLA`, `SYSOPKEY`.

## 7. Decisioni dell'11/12/2026 e punti ancora aperti
**Decise (domande a scelta multipla):**
1. **Versione = numero progressivo della compilazione in CI** (`GITHUB_RUN_NUMBER`, passato come `-DVL3_FW_BUILD`), più l'etichetta di 8 caratteri (il commit) nella busta.
2. **La chiave che firma è quella del sysop di ogni nodo:** una busta firmata per nodo. (La chiave di rilascio unica è scartata, per ora.)
3. **Conferma:** radio viva e 3 minuti di funzionamento sano; niente dipendenza da Internet.
4. **Si comincia dal Wi-Fi** (pagina del nodo sulla rete di casa).

**Ancora aperti:**
- **Quanti avvii in prova** (oggi 3) e che cosa fare dopo un ritorno indietro (oggi: la versione cattiva non si reinstalla da sola; per forzarla serve una busta con `allowDowngrade`, non ancora esposta).
- **Aggiornamento a gruppi** (un nodo per volta) e **compatibilità fra versioni** (la «minima» nella busta): oggi lo decide chi prepara le buste e chi aggiorna, non il nodo.
- **Firmare dal browser** per non passare dal PC (vedi tabella).
- **Bluetooth e radio:** stesso appoggio, trasporti nuovi; il comando 8 AGGIORNA del Sysop va collegato al guscio.
- **Il numero di compilazione e le compilazioni a mano:** un firmware compilato a mano ha versione 0 (qualunque busta con versione maggiore lo aggiorna).
- **Mobili:** la busta ha già il ruolo, ma la mobile non ha SD né due partizioni OTA (`huge_app.csv`): fuori da questa struttura.

## 8. Prove
```
make -C firmware/v3 test                    # comprende tests/test_ota.cpp: primitive, busta, vettori Python, appoggio, applicazione con guasti, ritorno indietro
python3 tests/sim/test_ota_image.py         # tools/ota_image.py: confezione, verifica, riga di comando
python3 tests/sim/test_vettori_firmware.py  # i vettori ota.txt sono quelli del riferimento Python
```

## 9. STUDIO (16/12/2026): aggiornamento da un indirizzo, con un tasto
**Richiesta dell'autore:** il percorso con la busta firmata sul PC è troppo complesso. Si studia **un campo libero dove scrivere l'indirizzo da cui prendere il firmware** e **un tasto, nella pagina di configurazione sulla rete di casa, che lo scarica da solo da GitHub**. **Per ora il nodo si aggiorna solo dal Wi-Fi**; il **sysop può mandare via radio un comando di aggiornamento** (il firmware non viaggia via radio). Bluetooth e radio come trasporto dell'immagine: **messi da parte**.
Questo studio **non scrive codice**. Le parti già scritte (appoggio sulla SD con ripresa, verifica, applicazione in prova, ritorno indietro, comando 8 del Sysop) restano e vengono riusate.

### 9.1 Come funzionerebbe
1. Nella sezione «Aggiornamento del firmware» della pagina del nodo: **campo «Indirizzo del firmware»** (di base quello del sito ufficiale, `…/firmware-v3/nodo_t3/`), tasto **«Cerca aggiornamento»** (legge `build.json` da quell'indirizzo e dice «installato 518, disponibile N») e tasto **«Scarica e installa»**.
2. Il nodo scarica il file a pezzi **nell'appoggio sulla SD** (gli stessi pezzi da 256 byte, con ripresa), lo verifica, e **solo a voce ferma** lo applica; poi il solito avvio «in prova» (3 minuti) e ritorno indietro se non si conferma.
3. La pagina mostra l'avanzamento (la richiesta di stato `/api/ota` c'è già) e l'esito.
4. **Comando via radio:** il sysop manda il comando firmato **8 AGGIORNA <versione>**. Il nodo, se è sul Wi-Fi, fa quello che farebbe il tasto: scarica **dal suo indirizzo già impostato** (l'indirizzo **non** viaggia nel comando: dalla radio nessuno può dirgli di scaricare da un altro posto), controlla che la versione sia quella chiesta, installa e risponde al sysop con un testo («AGGIORNO», «FALLITO: motivo»). Senza Wi-Fi risponde «NO WIFI».

### 9.2 Il nodo scarica da GitHub: che cosa serve (da verificare, niente è provato)
- **HTTPS dal nodo** (ESP32, `WiFiClientSecure`): serve verificare il certificato del sito, altrimenti chi controlla la rete di casa potrebbe dargli un altro file. Serve quindi **un certificato radice del sito** nel firmware (quale: **da controllare**; il sito è `iu5hju.github.io`). Non verificare il certificato è possibile ma toglie la protezione.
- **Memoria:** un collegamento HTTPS vuole un blocco di RAM grande; nel tuo log avviene con circa 70-80 kB liberi dopo la radio, ed è **stretto, da misurare**. Scaricare a pezzi piccoli nel ciclo principale, **mai con una sessione radio o una voce in corso**, per non fermare il ripetitore.
- **Dimensione:** circa 1,1 MB (il programma), qualche decina di secondi a qualche minuto sulla rete di casa.
- **Ripresa:** se `Range` è accettato dal sito si riprende dal pezzo che manca; **non verificato**; altrimenti si ricomincia da capo.
- **Servono la SD** (appoggio) **e il Wi-Fi collegato**.

### 9.3 La firma con la chiave del sysop: ABBANDONATA (decisione dell'autore, 16/12/2026)
**Si abbandona la logica della firma dell'immagine con la chiave del sysop** (HMAC nella busta, flag «firmata», regola «di base solo firmware firmato», una busta per nodo, `--key` sul PC). Era la parte che rendeva l'aggiornamento troppo complesso.
- **Che cosa pubblica la CI:** insieme al `.bin` una **busta senza firma** (`nodo.vl3f`: scheda, ruolo, versione, SHA-256, etichetta) e `build.json`, prodotte con `tools/ota_image.py pack` senza chiave. Una sola busta per tutti i nodi T3.
- **Che cosa controlla ancora il nodo** (restano, non dipendono dalla firma): la **scheda** e il **ruolo** (un nodo non accetta il firmware di una mobile), la **versione** più nuova di quella in funzione, il **CRC-32**, lo **SHA-256 uguale a quello di `build.json`** scaricato dallo stesso indirizzo, la lunghezza entro lo slot, la **verifica del certificato** di HTTPS (§9.2) e la **password della pagina** per usare il tasto.
- **Su chi si fida l'aggiornamento:** su chi scrive l'indirizzo (il sysop, con la password della pagina) e sul sito che lo serve. Non c'è più una firma che dimostri chi ha fatto il file: se qualcuno controlla il sito o la rete di casa **e** il certificato non è verificato, può dare al nodo un altro programma. Per questo la **verifica del certificato** diventa la protezione principale (§9.6, domanda 1).
- **Il comando via radio non cambia autenticazione:** il comando 8 AGGIORNA resta un comando Sysop con la sua autenticazione di sempre (non fa parte dell'immagine). Non serve più la chiave per firmare l'immagine, ma per **mandare i comandi** via radio quella chiave del sysop c'è ancora. **Da confermare con l'autore** (domanda 2).
- **Cade:** il campo «chiave del sysop» come requisito dell'OTA (il nodo oggi dice «chiave NON impostata: il nodo non accetta aggiornamenti OTA»: non sarà più vero), la firma sul PC, la firma nel browser.
- **Il caricamento a mano** della busta resta (senza firma), protetto solo dalla password della pagina.

### 9.4 Rischi dell'indirizzo libero
Un indirizzo sbagliato dà un 404 o un file non valido: il nodo lo **rifiuta al primo pezzo** (busta, scheda, ruolo, versione, SHA-256) e non cambia niente. Un indirizzo ostile richiede la password della pagina. Un nodo sul Wi-Fi con la rete compromessa è protetto solo dal certificato (§9.2).

### 9.5 Che cosa resta di quello che c'era
La **pagina con il caricamento di un file** e la **firma sul PC** restano come via avanzata (richiesta firmata), nascoste in una sezione «Avanzate»: non si togliono, per ora.

### 9.6 Da decidere
1. **Verifica del certificato di HTTPS** (senza firma è la protezione principale): sì, con la radice del sito nel firmware (quale: da controllare), oppure no (solo SHA-256, che viaggia sullo stesso canale e quindi non difende da chi sostituisce entrambi i file)?
2. **Comando radio 8 AGGIORNA:** resta autenticato con la chiave del sysop come ogni comando Sysop (solo per mandarlo, non per firmare l'immagine)? Oppure senza autenticazione (sconsigliato: chiunque in radio potrebbe far installare).
3. Il comando radio fa «scarica dal tuo indirizzo e installa», con risposta testuale al sysop?
4. La pagina con il caricamento a mano: nascosta in «Avanzate» o tolta?
5. Controllo automatico notturno di nuove versioni (senza installare): sì o no?

### 9.7 Risposte dell'autore (16/12/2026)
1. **Certificato HTTPS: non si verifica** (solo SHA-256). Scelta consapevole dell'autore: più semplice, non si rompe se il sito cambia certificato. **Rischio accettato e da ricordare:** lo SHA-256 viaggia sullo stesso canale del file, quindi **non protegge** da chi controlla la rete di casa o il sito e sostituisce tutti e due; restano le altre difese (scheda, ruolo, versione più nuova, lunghezza, CRC, password della pagina, avvio «in prova» con ritorno indietro). Vantaggio: niente radice nel firmware, meno memoria.
2. **Comando radio 8 AGGIORNA:** autenticato con la **chiave del sysop**, come ogni comando Sysop (la chiave serve per mandarlo, non per firmare l'immagine). Fa «scarica dal tuo indirizzo e installa» e risponde al sysop con un testo.
3. **Caricamento a mano di un file: tolto.** Resta solo il tasto che scarica dall'indirizzo. Conseguenza: **senza Internet non si aggiorna dalla pagina** (resta il cavo USB e la pagina di installazione).
4. **Controllo automatico notturno: no.** Solo a mano (tasto o comando del sysop); il nodo non esce su Internet da solo per questo.
**Ora lo studio è chiuso nelle scelte.** Prima del codice restano da fare: misurare la RAM libera per una connessione HTTPS (anche senza verifica serve un blocco grande), controllare se il sito accetta richieste a intervallo (`Range`) per la ripresa, e decidere il formato esatto di `nodo.vl3f` senza firma (campo «firmata» a 0). Le richieste `/api/ota/pezzo`, `/verifica`, `/applica` della pagina attuale vanno sostituite da `/api/ota/cerca`, `/scarica`, `/applica`, `/annulla`.

## 10. Il codice scritto (16/12/2026): che cosa c'è e che cosa NO
**Fatto e provato sul PC (server finto, nessuna rete vera):**
- `firmware/v3/src/ota_fetch.h` + `tests/test_ota_fetch.cpp` (33 controlli): unione dell'indirizzo, lettura di `build.json` (`build`, `tag`, `size`, `sha256`), «Cerca aggiornamento», scaricamento di `nodo.vl3f` a pezzi da 256 byte sull'appoggio, rifiuto al primo pezzo (scheda, ruolo, versione non più nuova), controllo CRC/SHA-256 della busta **e** che lo SHA-256 sia quello di `build.json`, flusso interrotto, SD che fallisce, annullamento, secondo tentativo da capo.
- **Nessuna ripresa:** ogni scaricamento riparte da capo (la ripresa con `Range` non è stata scritta).
- `ota_esp.h`: la regola «solo firmware firmato» è tolta (`requireSigned = false`, niente chiave).
- Pagina del nodo (`firmware/v3/web/nodo.html`, prova `tests/page/run_nodo_rete.js`): campo «Indirizzo del firmware», **Salva l'indirizzo**, **Cerca aggiornamento**, **Scarica e installa**, **Annulla**; il caricamento a mano è tolto. Rotte nuove: `POST /api/ota/indirizzo`, `/cerca`, `/scarica`, `/annulla`, `/applica` (interna), `GET /api/ota` (stato). Le rotte `/pezzo` e `/verifica` non ci sono più.
- CI (`.github/workflows/build.yml`, `tools/make_site.sh`): `build.json` porta anche `size` e `sha256` del programma; per `nodo_t3` si pubblica `firmware-v3/nodo_t3/nodo.vl3f` (busta non firmata). Il comando `ota_image.py pack` senza `--key` è provato sul PC; il passo della CI no, finché non gira.

**Scritto ma MAI compilato né eseguito su una scheda** (la CI è l'unica conferma): `main_nodo.cpp` (client `HTTPClient` + `WiFiClientSecure::setInsecure`, `otaTick()` esteso: cerca, scarica un po' per giro e fermo con la voce in corso, poi installa con la solita applicazione e l'avvio «in prova»). Non misurata la RAM libera per la connessione HTTPS. Non verificato che GitHub Pages risponda come previsto (reindirizzamenti, `Content-Length`).

**NON fatto:** il comando radio 8 AGGIORNA collegato al nodo vero (nel codice del nodo il Sysop via radio non è ancora collegato: resta solo la logica sul PC in `node_sysop.h`); risposta testuale al sysop; avviso sull'OLED; controllo notturno (deciso: no).

## 11. Prima prova su scheda dell'indirizzo (16/12/2026)
La pagina del nodo (versione 543) dice **«Non riesco a collegarmi all'indirizzo»** a «Cerca aggiornamento» (`https://iu5hju.github.io/VoLoRa-v3/firmware-v3/nodo_t3/`); il Wi-Fi del nodo funziona (si risolve e si collega a `iu5hju.ddns.net`). Il messaggio non diceva **perché**: aggiunto il motivo (codice di `HTTPClient`, errore TLS, memoria libera e blocco massimo) nel messaggio della pagina e nel diario `[ota] collegamento fallito: ...`. Sospetto principale, **non verificato**: la memoria per la connessione TLS (il nodo ha circa 100 kB liberi con Wi-Fi e Bluetooth). Con il nuovo firmware «Cerca aggiornamento» dirà quale. Nel diario del nodo il frame da 9 byte ora si chiama «BEACON «torno a R10»» e non «TESTO V3».

## 12. Modalità aggiornamento: il nodo scarica da solo (16/12/2026)

**Problema (log dell'autore):** con tutto acceso restano ~44 kB liberi e un blocco da 22 kB; il TLS verso GitHub ne chiede oltre 50 → «SSL - Memory allocation failed».

**Decisione dell'autore:** il nodo si aggiorna in autonomia e, durante l'aggiornamento, libera risorse. Il browser **non** fa da tramite.

**Come:** «Scarica e installa» salva il flag `otamode` e riavvia. All'avvio, con il flag, il nodo parte **senza** Bluetooth, guscio, ripetitore, server web e reflector. Restano radio ferma, OLED, SD e Wi-Fi. Poi cerca, scarica, verifica, installa e si riavvia in prova.
- **«Cerca aggiornamento» fa lo stesso** (decisione dell'autore 17/12/2026, dopo il log con «Memory allocation failed» a nodo normale): flag `otamode` = 2, il nodo si riavvia, cerca, salva la versione trovata (`otaavail`) e l'esito (`otares`) e torna normale; ci vuole circa un minuto.
- Un solo tentativo: il flag si azzera subito. Tempo massimo 10 minuti.
- L'OLED mostra «AGGIORNO» con la barra; il diario seriale stampa heap libero e blocco ogni 5 s.
- L'esito (`otares`) si vede nella pagina al riavvio normale.
- Voce ferma per alcuni minuti. Si parte solo con Wi-Fi, area OTA sulla SD e senza voce in corso.

**Provato su scheda (log dell'autore, T3, 17/12/2026, 07:35-07:38):** il nodo ha scaricato da solo dal sito la versione 552 e si è aggiornato dalla 551, ripartendo «in prova».
- Memoria in modalità aggiornamento: all'ingresso **113 kB liberi, blocco 102 kB**; durante il download **55 kB liberi, blocco 41-43 kB** (a nodo normale: 43 kB e blocco 20 kB, TLS fallito).
- Tempi: collegamento Wi-Fi 3 s, download circa 63 s, applicazione circa 86 s, in tutto circa 3 minuti.
- **Blocco in prova (17/12/2026):** con il firmware in prova i tasti «Cerca aggiornamento» e «Scarica e installa» sono **bloccati e arancioni** (anche il nodo rifiuta la richiesta): ogni riavvio in modalità aggiornamento contava come avvio di prova e un riavvio prima della conferma (3 minuti sani) faceva tornare il nodo indietro. L'autore aveva visto «avvio 3 di 3» dopo aver premuto i tasti.
- Restano da vedere: la conferma dopo 180 s di funzionamento sano e il caso di un download interrotto.


## 13. Da fare: feedback del comando AGGIORNA via radio (16/12/2026)

Quando la mobile manda al nodo il comando radio «AGGIORNA», serve un **feedback alla mobile** (ricevuto, riavvio in modalità aggiornamento, esito). Il nodo in modalità aggiornamento ha la radio ferma e la voce spenta per alcuni minuti: la mobile deve saperlo. **Da studiare in seguito** (decisione dell'autore): nessun codice scritto, niente deciso su formato e tempi.
