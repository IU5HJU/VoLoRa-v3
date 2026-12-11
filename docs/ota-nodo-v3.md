# L'aggiornamento OTA del firmware del nodo (struttura)

**Stato (11/12/2026): la struttura è scritta e provata sul PC; niente di tutto questo è nel firmware del nodo e niente è stato provato su schede.** Questo documento fissa come funziona l'aggiornamento, che cosa è già deciso (da `roadmap-nodo-v3.md`, Road2 e Road8), che cosa è scritto e che cosa resta da decidere e da fare. Il nodo è in altura e nessuno ci mette le mani: **un aggiornamento che non parte non deve mai lasciare la rete senza ripetitore.** Da questa idea vengono tutte le regole.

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
| **Colla con la scheda** | `PartitionOps` con `esp_ota_*` (`esp_ota_get_next_update_partition`, `esp_ota_begin`, `esp_ota_write`, `esp_ota_end`, `esp_ota_set_boot_partition`), `Storage` sulla SD, registro in NVS | **da scrivere** (non compilabile qui senza la scheda: la CI compila il nodo) |
| Chiamata di `onBoot`/`confirm` | `main_nodo.cpp`, all'inizio dell'avvio e nell'anello principale | **da scrivere** |
| Comando 8 AGGIORNA nel guscio | `node_shell.h`, `node_sysop.h` (`stagedValid`, `stagedVersion` dall'appoggio) | **da collegare** |
| Trasporto Wi-Fi | pagina del nodo (`/api/firmware`) e/o scarico da un indirizzo | **da fare** |
| Trasporto Bluetooth | app/pagina del telefono | **da fare** |
| Trasporto via radio | oggetto V3 di tipo «firmware» (il protocollo ha CRC e ripresa) | **da fare, per ultimo** |
| Preparare la busta in CI | un passo che chiama `tools/ota_image.py pack` | **da fare** |
| Provare su una scheda vera | Wi-Fi con partizioni doppie e ritorno indietro su una T3 (Road2, «prima misura») | **da fare** |

## 7. Da decidere (le domande vere)
1. **La numerazione.** `node_sysop.h` e la busta usano una versione **numerica a 16 bit**; oggi il firmware ha solo l'etichetta del commit (`LCR_VERSION`, per esempio `b7ff633`). Proposta: **il numero progressivo della compilazione in CI** (`GITHUB_RUN_NUMBER`, crescente, entra in 16 bit per anni) passato come `-DVL3_FW_BUILD=...`, più l'etichetta di 8 caratteri nella busta. *Da confermare.*
2. **La chiave che firma.** Con la regola decisa («la chiave del sysop del nodo firma tutto») **ogni nodo ha la sua busta firmata**: per una rete di nodi vuol dire una busta per nodo. Alternativa: una **chiave di rilascio** unica, nel nodo accanto a quella del sysop (firma solo i firmware, non i comandi): una sola busta per tutti, ma una chiave in più da custodire e da mettere sul nodo. *Da decidere: restare con la chiave del nodo (più sicuro, più lavoro) o aggiungere la chiave di rilascio (una busta per tutti).*
3. **Il trasporto per cominciare.** Consiglio: **Wi-Fi** (il nodo ha già Wi-Fi, pagina web e reflector), perché è la «prima misura» della roadmap e prova da subito applicazione e ritorno indietro; Bluetooth e radio dopo, sullo stesso appoggio.
4. **Conferma:** 180 s e radio viva bastano, o si vuole anche «collegato al reflector» (quando c'è Internet)? Un nodo senza Internet non deve restare in prova per sempre.
5. **Quanti avvii in prova** (oggi 3) e **che cosa succede dopo il ritorno indietro** (oggi: la versione cattiva non si reinstalla da sola, il sysop può forzarla a mano).
6. **Aggiornamento a gruppi** (un nodo per volta) e **compatibilità fra versioni** (la «minima» nella busta): oggi lo decide chi prepara le buste e chi manda i comandi, non il nodo.
7. **Aggiornare le mobili** con lo stesso sistema? La busta ha già il ruolo; la mobile non ha SD né due partizioni OTA (`huge_app.csv`): fuori da questa struttura.

## 8. Prove
```
make -C firmware/v3 test                    # comprende tests/test_ota.cpp: primitive, busta, vettori Python, appoggio, applicazione con guasti, ritorno indietro
python3 tests/sim/test_ota_image.py         # tools/ota_image.py: confezione, verifica, riga di comando
python3 tests/sim/test_vettori_firmware.py  # i vettori ota.txt sono quelli del riferimento Python
```
