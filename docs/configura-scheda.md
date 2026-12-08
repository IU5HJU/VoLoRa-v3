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
