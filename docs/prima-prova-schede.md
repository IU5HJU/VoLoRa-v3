# Prima prova su schede: testi senza telefono e ora dai beacon

**Scopo:** provare per la prima volta su schede vere due cose che finora esistono solo sul PC: il **testo predeterminato senza telefono, GPS né NTP** e l'**ora che passa da una scheda all'altra con i beacon**. Sono le due novità più semplici da provare (nessun codec, nessun ruolo di nodo) e che il firmware attuale già collega: `TEXT`, `SENDTEXT`, `LOC`, `BEACON` e `ORA` sulla seriale.

**Stato:** procedura **non ancora eseguita**. Il firmware è compilato dalla CI per T3, T-Beam e Heltec V3 ma **mai eseguito**: dalla prova possono uscire errori che il PC non vede, ed è il suo scopo. Per la sicurezza del ricevitore (attenuazione 60-100 dB, mai senza carico) vale [prove-laboratorio-v3.md](prove-laboratorio-v3.md).

## Materiale
- **Due schede uguali** (T3, T-Beam o Heltec V3 a 433 MHz) con il firmware `mobile_*` della [pagina di installazione](../site/firmware-v3.html), antenne e attenuatori come in [prove-laboratorio-v3.md](prove-laboratorio-v3.md). Un telefono con la pagina della scheda (solo per P-b).
- Un computer con monitor seriale a **115200 baud** su ogni scheda (o due terminali).

## Preparazione (una volta, su ogni scheda)
1. `CALL IU5HJU` sulla prima e `CALL IZ5FSN` sulla seconda. La scheda si riavvia.
2. `FREQ` uguale su tutte e due (di partenza 433,475 MHz) e `POWER 2` con le attenuazioni di [prove-laboratorio-v3.md](prove-laboratorio-v3.md).
3. `LOG CLEAR`.
4. `LOC JN53ml` (il vostro locatore a 6 caratteri): è la posizione dei testi inviati senza telefono né GPS. Risposta attesa: `OK locatore JN53ml (salvato)…`.

## P-a. Testo predeterminato senza telefono (nessun telefono collegato)
| Passo | Sulla scheda A | Atteso |
|---|---|---|
| 1 | `TEXT 1 Arrivo tra 10 minuti` | `OK text1=Arrivo tra 10 minuti` |
| 2 | `TEXT` | l'elenco dei cinque posti, il primo pieno |
| 3 | `TEXT 2 a{b` | `ERR testo non valido (1-150 caratteri ASCII stampabili, senza { e })` |
| 4 | **spegni e riaccendi A**, poi `TEXT 1` | `TEXT1=Arrivo tra 10 minuti` (si è salvato in memoria) |
| 5 | `SENDTEXT 1` | `OK invio TEXT1` e nel registro `testo 1 inviato (… byte, due copie)` |

**Sulla scheda B** deve comparire **una sola volta**: `TESTO da IU5HJU (JN53ml) RSSI -… SNR …: Arrivo tra 10 minuti`, e sul display `TESTO IU5HJU` per 4 s. Controlla con `LOG`: **una riga**, non due (la seconda copia è scartata). Ripeti `SENDTEXT 1` dopo almeno un minuto: deve comparire una seconda volta (un altro invio).

**Senza `LOC` e senza telefono** `SENDTEXT 1` deve rispondere `ERR manca la posizione: LOC <locatore> (o telefono/GPS)` e **non trasmettere**: è la regola sulla posizione.

Segna: RSSI e SNR letti da B, il tempo fra `SENDTEXT` e la comparsa, il numero di copie sentite.

## P-b. Ora dal telefono, poi dai beacon
1. **Scheda A:** collega il telefono alla pagina (Wi-Fi o Bluetooth, [prove-laboratorio-v3.md](prove-laboratorio-v3.md)); la pagina manda l'ora (`C_TIME`). Poi `ORA` sulla seriale deve dire: `ora UTC … sorgente ora di sistema del cellulare (NTP o GPS), incertezza 100 ms…`.
2. **Scheda B:** nessun telefono. `ORA` deve dire `ora UTC: nessuna`.
3. Su **A** e su **B**: `BEACON ON` (risposta `OK BEACON acceso…`). I beacon partono ogni 30 s circa.
4. Dopo 1-2 minuti, su **B**: `ORA` deve dire **`sorgente BEACON di un'altra stazione (1 salti)`** con incertezza **circa 110 ms** (100 della sorgente + 10 per il salto, più la deriva).
5. Confronta l'ora di A e di B con `ORA` nello stesso istante (due terminali affiancati, o la stessa ora letta da un orologio di riferimento): **la differenza deve stare dentro l'incertezza**. È il numero più importante della prova.
6. Se hai una terza scheda **C** (con un attenuatore in più fra A e C, così che C senta solo B): dopo altri 1-2 minuti `ORA` su C deve dire `2 salti` e circa 120 ms.

Segna: sorgente, incertezza, salti, la differenza misurata fra le due ore, il tempo prima che B adotti l'ora.

## P-c. Ora spenta
Sulla scheda B spegni e riaccendi **senza** A accesa e senza telefono: `ORA` deve dire `nessuna`; `SENDTEXT 1` (con `LOC`) deve **comunque** trasmettere.

## Cosa mandarmi
- Il **registro** di ogni scheda (`LOG`, salvato in un file) e le righe di `ORA`, `TEXT`, `STATO`.
- Per ogni passo: **passato / non passato** e, se non passato, cosa si è visto.
- Attenuazione totale, `POWER`, `FREQ`, scheda e ambiente del firmware.
- Se qualcosa non risponde o la scheda si riavvia da sola: l'ultimo `LOG` e il **motivo dell'ultimo riavvio** (compare nel registro).

## Cosa può andare male (e cosa vorrebbe dire)
| Sintomo | Probabile causa |
|---|---|
| `TEXT` non risponde | la riga seriale lunga: il buffer è di 200 caratteri |
| B non riceve il testo | frequenze diverse, attenuazione eccessiva, B su un gradino diverso da R10 (il frame TESTO va a R10) |
| B riceve **due** volte | l'identificativo cambia fra le copie (errore) |
| B non adotta l'ora | beacon spento, l'incertezza di A oltre 1000 ms, o i beacon persi (1 su 10 è normale) |
| La differenza fra le ore supera l'incertezza | i 10 ms per salto sono troppo ottimistici o la deriva è peggiore: **dato prezioso**, da riportare |
| Riavvii o blocchi | la RAM statica delle schede classiche è al limite: da riportare con il registro |
