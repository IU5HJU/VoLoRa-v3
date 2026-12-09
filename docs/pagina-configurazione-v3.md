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

## Perché le impostazioni sembrano perdersi (da chiarire con l'autore)
Per costruzione non dovrebbero: nvs resta dov'è. Si perdono se la scheda viene **cancellata del tutto** (opzione «cancella la flash» del flasher o `esptool erase_flash`, o un'immagine che comprende anche nvs) o se compare un **namespace NVS nuovo** (`vl3`/`vl3nodo`: non cambiarli). Il file di backup serve proprio a questo. Se ti capita di perdere le impostazioni dopo un aggiornamento normale dalla pagina, dimmi cosa hai fatto: va cercato.

## Da fare
- La stessa lista dei campi anche per la **mobile** (frequenza, potenza, GPS, volume...: già nella pagina) con il salvataggio su file.
- **Installazione e configurazione in un'unica pagina** (come la v2: i due passi uno sotto l'altro); oggi sono `firmware-v3.html` e `scheda.html` collegate.
- Prova **su schede** della pagina con il nodo vero.
