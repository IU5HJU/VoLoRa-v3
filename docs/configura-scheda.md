# Configurare la scheda mobile: prima via USB, poi l'app (08/12/2026)

**Stato: pagina e comandi provati sul PC (scheda finta su Web Serial) e compilati dalla CI; mai con una scheda vera.**

## Il problema
Il nominativo si dava dalla seriale (`CALL`) e da quel momento il Bluetooth prende il nome «VoLoRa-V3 <nominativo>» (la scheda si riavvia per annunciarlo). Per chi ha solo il telefono era un ostacolo: bisognava un monitor seriale. E l'app chiedeva i permessi in momenti diversi.

## Il percorso consigliato
1. **Firmware:** [firmware-v3.html](../site/firmware-v3.html) (scheda mobile con la voce).
2. **Configurazione iniziale via USB:** [site/scheda.html](../site/scheda.html), ripresa dalla pagina di configurazione della v2 (Chrome o Edge su PC, Web Serial, 115200 baud). Collega la scheda e imposta:
   - **nominativo** (`CALL`): la scheda si riavvia da sola e la pagina aspetta che ripartano il nome e il codice Bluetooth; senza nominativo un avviso lo dice;
   - **locatore** (`LOC`), **frequenza** (`FREQ`), **potenza** (`POWER`);
   - **Bluetooth:** mostra il nome per il telefono e il **codice di abbinamento** (fisso, `BTCODICE`); «Codice nuovo» (`BTCODICE NUOVO`) ne crea un altro e cancella gli abbinamenti;
   - **verifica audio** (`MICMIS`, `TONI RF`, `PROVACODEC`: [voce-standard-v3.md](voce-standard-v3.md), sezione 7), con «Passa alla Voce standard» se la scheda è in modo Dati.
3. **App APK:** «Collega», si sceglie la scheda e si scrive il codice quando Android lo chiede. Da qui si può continuare a impostare tutto anche dall'app (modo esperto).

## Permessi dell'app
Prima l'app chiedeva la posizione al collegamento Bluetooth e **di nuovo** al pulsante GPS (e, sui telefoni con Android 12 e successivi, prima il Bluetooth a parte). Ora una sola richiesta, **alla prima ricerca della scheda**, con tutto insieme: **Bluetooth** (cercare e collegarsi) e **posizione** (la posizione e l'ora GPS del telefono). Plugin `GpsTime.richiediPermessi` ([app/android-src/GpsTimePlugin.java](../app/android-src/GpsTimePlugin.java)), chiamato da `ble-shim.js` prima di inizializzare il Bluetooth; con la posizione già concessa il WebView non chiede più niente al pulsante GPS. Prima di Android 12 il Bluetooth non ha permessi a parte e basta la posizione (che serve anche per cercare le schede). **Non provato su un telefono.**

## Limiti
- Web Serial non c'è sul telefono: la pagina USB è per PC. Le stesse impostazioni sono nell'app (modo esperto) e sulla seriale.
- Un telefono già abbinato con un codice vecchio va rimosso dal Bluetooth di Android dopo `BTCODICE NUOVO`.

## Primo collegamento dell'app: due difetti trovati dalle schermate del 08/12/2026
1. **«Collegamento non riuscito: Writing characteristic failed with status code 201»** al primo collegamento, poi il secondo tentativo riusciva. Causa (dedotta dal comportamento, non da un registro Bluetooth): la caratteristica è cifrata (codice a 6 cifre) e Android mostra la finestra del codice solo alla prima operazione cifrata; l'app andava avanti senza aspettare la fine dell'abbinamento e la prima scrittura falliva per l'autenticazione. **Correzione** (`app/src/ble-shim.js`): dopo il collegamento si aspetta che la scheda risulti abbinata (fino a 45 s, il tempo di scrivere il codice) e le scritture che falliscono per l'autenticazione si ritentano da sole fino a tre volte. Provata con un Bluetooth finto (abbinamento che si completa dopo qualche domanda e prime due scritture fallite); **non su un telefono**.
2. **«Non riuscito: nessuna risposta dalla scheda»** premendo un'impostazione. Causa (probabile: quale pulsante fosse non si vede dalla schermata): i comandi che riavviano la scheda (nominativo cambiato, modo Dati/Voce, `BTCODICE NUOVO`) la riavviavano **dentro il comando**, prima di mandare la risposta all'app. **Correzione** (`firmware/v3/src/main_mobile.cpp`, `requestRestart`): la risposta esce, poi un mezzo secondo dopo la scheda si riavvia (il conto riparte se la risposta è ancora in invio). Il telefono vede la risposta e poi il collegamento che cade; va ricollegato.

