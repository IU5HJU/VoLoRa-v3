# Il sito del progetto: una mappa, un percorso (09/12/2026)

**Problema (segnalato dall'autore):** la pagina di installazione del firmware e la pagina di configurazione erano due pagine separate, senza collegamento: chi installava il firmware non sapeva dove configurarlo. Non si fanno venti pagine non correlate: il sito ha **poche pagine, ognuna con un compito, e un percorso unico**.

## La mappa del sito
| Pagina | A chi serve | Cosa fa |
|---|---|---|
| `index.html` (Home) | tutti | dice che cos'è VoLoRa V3 e manda a tre strade: **1. installare**, **2. usare** (telefono e app), **3. capire** (i modi radio); in fondo gli studi |
| **`configura.html`** | chi ha una scheda | **il percorso completo in una pagina**: 1. scegli la scheda (mobile o nodo) · 2. installa il firmware · 3. collega e configura (USB, un solo riavvio, file di backup) · 4. usa la scheda (app Android e telefono per la mobile; pagina sulla rete di casa e reflector per il nodo) |
| ~~`telefono.html`~~ | — | **TOLTA dal sito il 25/12/2026** (decisione dell'autore: superata dall'app **VoLoRa Chat**). Il vecchio indirizzo pubblicato rimanda alla Home. Il file `site/telefono.html` resta **solo nel repository**, perché la vecchia app Android (`app/`) e le sue prove (`run_telefono*.js`, `run_app_shim.js`) lo usano; non e' piu' pubblicato ne' collegato |
| `modi.html` | chi vuole capire | i modi radio e come si accordano le stazioni (generata da `tools/gen_doc_modi.py`) |
| `misura.html`, `mappa.html` | studi e strumenti | il firmware di misura (non è il V3) e la mappa prototipo: raggiungibili solo dalla Home, in fondo |
| `scheda.html`, `firmware-v3.html`, `nodo.html` | vecchi indirizzi | **rimandano a `configura.html`**: i vecchi collegamenti continuano a funzionare |

Ogni pagina ha la stessa **barra in alto** (`nav.js`: Home · Installa e configura · I modi radio), un solo posto da modificare; non compare nell'app Android.

## Il percorso di chi ha una scheda nuova
1. **Home** → «Ho una scheda da installare» → `configura.html`.
2. **Passo 1:** sceglie la scheda; la pagina dice se è una **mobile** o un **nodo** e cambia di conseguenza il passo 4.
3. **Passo 2:** installa (ESP Web Tools; le impostazioni salvate restano; a installazione finita la pagina manda da sola al passo 3).
4. **Passo 3:** collega via USB (Web Serial): la pagina **riconosce da sola** mobile o nodo (`CFG`) e mostra le impostazioni giuste; la scheda si riavvia **una volta**.
5. **Passo 4:** per la mobile l'app Android (e il codice Bluetooth del passo 3); per il nodo la pagina sulla rete di casa (indirizzo e password si leggono nel passo 3) e il reflector.

## Regole per chi modifica il sito
- Un compito per pagina; ogni pagina dice dove si va **dopo** (nessun vicolo cieco). Un contenuto nuovo si aggiunge a un passo di `configura.html` o a una pagina esistente, non in una pagina nuova.
- Le impostazioni delle schede si cambiano da `configura.html` (USB) o dalla pagina sulla rete di casa del nodo: **mai chiedere comandi a mano dalla seriale** ([pagina-configurazione-v3.md](pagina-configurazione-v3.md)).
- I nomi delle pagine pubblicate non si cambiano senza lasciare un rimando (come `scheda.html` e `firmware-v3.html`).

## Provato
`node tests/page/run_v3.js _site` (i quattro passi, il ruolo mobile/nodo, il rimando al passo 3 a installazione finita, la barra), `run_scheda.js` e `run_scheda_nodo.js` (la configurazione, ora su `configura.html`), `run.js` (il firmware di misura, ora `misura.html`), `test_doc_modi.py`. **Non provato:** il flasher vero (ESP Web Tools è sostituito da un componente vuoto nei test) e la pagina con una scheda vera.

## Pulizia della pagina «Installa e configura» (16/12/2026)
- **Ritirato il «modulo per il sysop»** (`nodo.html`, ruoli gateway/pappagallo per la v2, attesa dopo il QSO v2, lock v2): non serviva più, ora rimanda a `configura.html`. Tolta anche la sua prova (`run_nodo.js`).
- **Chiave del sysop:** il testo non dice più che serve per l'aggiornamento del firmware (non serve: l'aggiornamento è dalla pagina del nodo, solo Wi-Fi, [ota-nodo-v3.md](ota-nodo-v3.md)).
- **Aggiornamento del nodo senza cavo:** detto nel passo 2 e nel passo 4.
- Spiegazioni sul ripetitore e sul BEACON a R10 accorciate; il registro della scheda è in fondo alla pagina.
- Provato sul PC: `run_scheda.js` e `run_scheda_nodo.js`. `run_v3.js` gira solo con il sito assemblato dalla CI (servono i firmware).

## App sul sito (25/12/2026)
- Il sito parla **solo dell'app VoLoRa Chat**: Home (card 2) e passo 4 di `configura.html` rimandano al rilascio `chat-dev` su GitHub (`.../releases/download/chat-dev/VoLoRa-Chat.apk`). **Non si pubblica piu' ne' la pagina «Telefono e app» ne' la vecchia `VoLoRa-V3.apk`** (`tools/make_site.sh`: la vecchia app si costruisce ancora in CI ma non finisce nel sito; `telefono.html` pubblicato e' solo un rimando alla Home).
- Resta la **pagina di configurazione** (`configura.html`, passo 3: impostazioni iniziali via USB). Prova: `run_v3.js` controlla il collegamento a VoLoRa Chat e la barra senza «Telefono e app».
