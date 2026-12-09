# Pagina di installazione e configurazione V3 (09/12/2026)

**Richiesta dell'autore (09/12/2026):** niente più comandi dalla seriale e riavvii a mano; prendere spunto dal progetto VoLoRa (v2), che ha già una pagina web di installazione e configurazione solida; le impostazioni devono restare dopo ogni aggiornamento del firmware.

## Cosa fa la v2 (letto in `third_party/VoLoRa-v2`, sola lettura)
- **Installazione:** pagina `site/index.html` con **ESP Web Tools** (`<esp-web-install-button>` + `manifest.json` per scheda); `new_install_prompt_erase: false`.
- **Impostazioni:** nella partizione **nvs (0x9000, 0x5000 byte)**; il flasher scrive solo bootloader, tabella, otadata e programma, quindi aggiornare **non** le cancella. `tools/check_partitions.py` fa **fallire la compilazione** se una tabella nuova sposta nvs, otadata o app0, e la CI lo lancia per ogni scheda.
- **Configurazione:** Web Serial dalla stessa pagina, comandi `CFG ...` con risposte leggibili dalla macchina.

## Cosa avevamo e cosa abbiamo aggiunto
- **Già uguale alla v2:** `site/firmware-v3.html` (ESP Web Tools, quattro parti agli indirizzi di sempre, senza cancellare nvs) e le impostazioni in NVS (`vl3` mobile, `vl3nodo` nodo): gli indirizzi di nvs e otadata sono quelli della v2 e non cambiano fra le tabelle `huge_app` (mobile) e `min_spiffs` (nodo).
- **Mancava:** (1) il **controllo delle partizioni** in CI: ora `tools/check_partitions.py` (stesso controllo della v2) su ogni firmware V3 e `tests/sim/test_check_partitions.py`; (2) la **configurazione del nodo dalla pagina**: la pagina `site/scheda.html` ora **riconosce se la scheda è una mobile o un nodo** (`CFG ruolo=nodo ...`) e per il nodo mostra nominativo, locatore, Wi-Fi, reflector (indirizzo, porta, id, chiave), ripetitore e SSID APRS, con **un solo «Salva e riavvia»**: la pagina manda `AUTORIAVVIO OFF`, i comandi (prima nominativo e locatore, poi il ripetitore che li richiede), poi **un solo `RIAVVIA`**, aspetta che il nodo riparta e rilegge tutto; i segreti non restano nei campi; (3) **salvataggio e ripristino delle impostazioni su file** (`volora-nodo-<nominativo>.json`, con anche la password del Wi-Fi e la chiave del reflector): per una scheda cancellata o un nodo nuovo; (4) il nodo risponde a `CFG`, `CFG SEGRETI`, `AUTORIAVVIO ON|OFF` e `RIAVVIA`; dopo `CALL`, `REFLETTORE` e `RIPETITORE` si riavvia da solo se i comandi arrivano dalla seriale a mano.
- **Provato sul PC:** `node tests/page/run_scheda_nodo.js site` (nodo finto su Web Serial: tutto insieme con un solo riavvio, errori, niente-da-salvare, file e ripristino), `run_scheda.js` (la mobile, invariata), `tests/sim/test_check_partitions.py`. **Non provato su schede:** il comando `CFG` del nodo e i nuovi comandi (si compilano solo in CI), il salvataggio dalla pagina vera.

## Un solo «Salva» anche per la mobile (09/12/2026)
La pagina della mobile aveva quattro pulsanti «Imposta» (nominativo, locatore, frequenza, potenza): contraddiceva la scelta di un solo salvataggio. Ora c'è **un solo «Salva»**: manda solo i campi cambiati, prima locatore, frequenza e potenza (non riavviano), per ultimo il nominativo; la scheda si riavvia **una volta sola e solo se cambia il nominativo** (per annunciare il nome Bluetooth). Provato: `run_scheda.js`. Regola per ogni pagina di configurazione: **niente pulsanti «Imposta» uno per campo**.

## Frequenza e potenza del nodo (09/12/2026)
Mancavano nelle due pagine del nodo (USB e rete di casa): ora ci sono, come nella mobile. Il nodo risponde a `FREQ [MHz]` (campo di sintonia del chip; si salva e si applica **al riavvio**) e `POWER [dBm]` (da `pmin` a +17 dBm, si applica subito e si salva), li rilegge all'avvio, e `CFG` stampa `freq=`, `power=`, `pmin=`, `pmax=`. Le pagine salvano tutto con lo stesso unico «Salva e riavvia». Provato sul PC: `test_nodo_web.cpp`, `run_scheda_nodo.js`, `run_nodo_rete.js`; **non su schede** (`main_nodo.cpp` si compila solo in CI).

## Fondo del microfono e volume ritoccabili a mano (09/12/2026)
La pagina V3 sapeva solo **misurare** il fondo del microfono: mancava il ritocco a mano che la v2 ha (campo con − e +, da −80 a −36 dBFS, ogni modifica salvata e subito valida, con il testo che spiega più alto/più basso). Il firmware ha il comando `VMIC` e `VOL` da sempre; ora la pagina (sezione «Verifica audio») ha il **fondo del microfono** e il **volume** con − e +, che si salvano e valgono subito e restano accoppiati alla misura automatica. Servono i modi Voce (in Dati i campi sono spenti). Aggiunto anche il **GPS** (T-Beam) nel «Salva» della mobile.

**Confronto campo per campo con la pagina v2 (fatto il 09/12/2026):**
| Campo della v2 | V3 |
|---|---|
| Nominativo, frequenza, potenza, volume, fondo del microfono, posizione (QTH), GPS | nella pagina della mobile (posizione = locatore, sempre trasmessa) |
| Rete Wi-Fi e password, reflector (indirizzo, porta), id e chiave, SSID APRS | nel nodo (USB e rete di casa) |
| Testo del sysop del nodo (`NODETEXT`), intervallo di identificazione (`IDINT`) | **aggiunti**: nel nodo `NODOTESTO` (fino a 40 caratteri, di base «Nodo VoLoRa V3») e `IDINT` (1-10 minuti, di base 10) |
| Modalità della scheda (`ROLE`) | nel V3 il nodo è «ripetitore isofrequenza» sì/no |
| Nome facoltativo del nodo (casa, mare…) | sta nel file dei client del reflector (lato server) |
| Testi predefiniti, Sysop | nell'app Android / pagina del telefono |
| MeshCom (escursione sulle reti di testo a 433,175 MHz) | **non c'è nel V3** (la v2 ce l'ha, provato in aria l'11/11/2026): vedi [firmware-v3.md](firmware-v3.md) |
| Profili, shift, frequenze Range/Messaggio/Diretta, Morse FM, monitor RX | **non hanno senso nel V3** (un solo canale di voce standard, modi diretti negoziati) |

## Il reflector di partenza (09/12/2026)
Nelle due pagine di configurazione del nodo il campo del reflector parte con **`iu5hju.ddns.net`** (porta 5400): è l'unico reflector V3 per ora; il campo resta modificabile. Se il nodo non ha ancora un reflector e nel modulo ci sono solo l'indirizzo e la porta di partenza (niente id del nodo né chiave), il reflector **non si tocca** e non è un errore: servono id e chiave per collegarsi.

## Aggiornare o scheda da zero (09/12/2026, come la v2)
La v2 lascia scegliere nel flasher: il manifest ha `new_install_prompt_erase: true`, quindi ESP Web Tools mostra la casella **«Erase device»** (di base **non** spuntata: si aggiorna e le impostazioni restano; spuntata: scheda da zero, cancella tutta la flash). Nel V3 i manifest avevano `false`: la scelta non c'era. Ora `tools/make_site.sh` scrive `true` per i firmware V3 (e per il firmware di misura) e `configura.html` spiega le due scelte nel passo 2. Provato: `run_v3.js` (il manifest e il testo); il comportamento vero della casella è di ESP Web Tools, non provato su una scheda.

## Perché le impostazioni sembrano perdersi (da chiarire con l'autore)
Per costruzione non dovrebbero: nvs resta dov'è. Si perdono se la scheda viene **cancellata del tutto** (opzione «cancella la flash» del flasher o `esptool erase_flash`, o un'immagine che comprende anche nvs) o se compare un **namespace NVS nuovo** (`vl3`/`vl3nodo`: non cambiarli). Il file di backup serve proprio a questo. Se ti capita di perdere le impostazioni dopo un aggiornamento normale dalla pagina, dimmi cosa hai fatto: va cercato.

## La pagina sulla rete di casa (09/12/2026, come il VoLoRa v2)
Come la «pagina di gestione sulla rete di casa» della v2 (`src/wifi_config.cpp`, `beginLan`): quando il nodo è collegato al Wi-Fi serve **`http://<indirizzo>/`** (e `http://vl3-<nominativo>.local/`), con utente **`volora`** e una **password di 8 cifre casuali** generata la prima volta e salvata nella scheda (la mostra la pagina USB con «Mostra», `CFG SEGRETI`, o la riga `[web]` all'avvio). Server **ESPAsyncWebServer** (stesse librerie e versioni della v2: AsyncTCP 3.5.0, ESPAsyncWebServer 3.12.1).
- **Stesse impostazioni della pagina USB** (nominativo, locatore, Wi-Fi, reflector, ripetitore, SSID APRS) con **un solo riavvio**: il modulo manda tutto in una richiesta, il nodo **valida** (`src/nodo_web.h`, provato sul PC: `tests/test_nodo_web.cpp`), il ciclo principale salva e riavvia; la pagina aspetta e rilegge. Campo vuoto = invariato; password del Wi-Fi e chiave del reflector **non escono mai** dal nodo (la pagina vede «salvata»); se cambi solo la porta del reflector resta la chiave salvata. Mostra anche lo stato: Wi-Fi, collegamento al reflector (V3), ripetitore.
- **La pagina è un solo file** (`firmware/v3/web/nodo.html`) trasformato in `src/nodo_page.h` da `tools/gen_nodo_page.py` (la CI controlla che sia aggiornato).
- **Provato sul PC:** `node tests/page/run_nodo_rete.js` (la pagina con un nodo finto: lettura, errori, salvataggio con riavvio, «niente da salvare»), `tests/test_nodo_web.cpp` (validazione e JSON senza segreti), la pagina USB mostra indirizzo e password. **Non provato su schede:** il server, l'autenticazione, il riavvio e la RAM (il server e il task di rete costano memoria al nodo, che con Wi-Fi e ripetitore aveva circa 85 kB liberi: `MISURA` prima e dopo; `main_nodo.cpp` si compila solo in CI).
- **Sicurezza:** HTTP con autenticazione base sulla rete di casa, come la v2; non esporre la porta 80 del nodo su Internet.

## Da fare
- La stessa lista dei campi anche per la **mobile** (frequenza, potenza, GPS, volume...: già nella pagina) con il salvataggio su file.
- ~~Installazione e configurazione in un'unica pagina~~ **Fatto il 09/12/2026**: `configura.html`, vedi [sito-v3.md](sito-v3.md) (`scheda.html` e `firmware-v3.html` rimandano lì).
- Prova **su schede** della pagina con il nodo vero.
