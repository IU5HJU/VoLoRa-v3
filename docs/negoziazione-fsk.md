# Perché nelle prove non si vede la negoziazione FSK: cosa dice il codice (03/12/2026)

**Domanda dell'autore:** nelle prime prove di invio delle immagini con il firmware di test non si è mai vista la negoziazione dei modi FSK (R0, R1, R2). **Risposta dalla lettura del codice e dalle prove sul PC.** Nessun dato su schede: il registro delle prove non dice come sono andati i tentativi.

## Cosa fa il codice
1. **I gradini FSK sono annunciati.** Il test su `rungMask()` (stessa funzione del firmware) dà per due schede **SX1278** (T3, T-Beam SX1278) a 433,5 MHz **R0-R11**; con TCXO anche R12-R14. Su **SX1262** manca R0 (a 433,5 MHz il chip arriva a circa 142 kbit/s, R0 ne vuole 150): R1-R11. Fra una SX1278 e una SX1262 i gradini comuni partono da R1 (e senza R3).
2. **Il mittente prova prima il più veloce che regge.** Dalla risposta all'HELLO (livello a R10) la negoziazione sceglie, fra i gradini comuni in ordine di velocità, **il primo con almeno 6 dB di margine** sulla sensibilità calcolata (poi 3 dB come ripiego). Le sensibilità FSK sono **R0 -102, R1 -103, R2 -106 dBm**: l'FSK viene scelto per primo **se il livello ricevuto supera circa -96 dBm** (R0), -97 (R1) o -100 dBm (R2).
3. **Sul PC funziona:** `tools/sim_immagini.py` con due SX1278 a -40, -60, -70 e -90 dBm negozia **R0** (MODE_SET, MODE_ACK, PROBE a R0, poi 20 kB in 16 s).
4. **Se la prova a R0 non riesce il mittente scende in silenzio** al gradino più lento successivo (R1, R2, R3...) e infine ai LoRa: per l'operatore l'FSK «non si vede mai». È coerente con quello che l'autore ha osservato.

## Le due spiegazioni possibili
- **A. Il livello era sotto -96 dBm** (antenne scollegate o attenuate, schede lontane o in locali diversi, potenza ridotta): allora la scelta di un LoRa è corretta.
- **B. I tentativi FSK falliscono sulla radio vera** e il mittente ripiega sul LoRa. Sul codice ho trovato **punti non verificati su schede**, non errori accertati:
  - ogni cambio di gradino fa **la configurazione completa del chip** (`begin()` di RadioLib: reset e calibrazioni) su **tutte e due** le schede; il protocollo aspetta solo `kGuardS` = **0,15 s** dopo il cambio prima di mandare le PROBE: se il chip impiega di più, le PROBE a R0 non vengono sentite;
  - l'FSK sull'SX1278 usa la **banda di ricezione** scelta dalla tabella del chip (166,7 kHz per R0, 125 kHz per R1) e la **sincronia** di default (0x12AD): non mai provate fra due schede;
  - i frame FSK dell'SX1278 sono **al massimo 64 byte** (FIFO), di fatto 54: sta nei frame del protocollo, ma la lunghezza variabile con CRC non è mai stata provata;
  - il **TCXO**/quarzo (10 ppm per scheda): a 150 kbit/s l'errore di frequenza pesa poco.

## Cosa si vede ora (nuovo, nel registro della scheda)
Per distinguere A da B il firmware ora scrive nel registro (`LOG`, pagina del telefono «Registro della scheda»):
- all'inizio di ogni invio: `negoziazione: livello stimato -52 dBm, gradini comuni: R0 R1 ... R11, il più veloce con 6 dB di margine: R0` (o «nessuno (livello basso)»);
- a ogni cambio di gradino durante l'invio: `gradino R0 (FSK), livello stimato -52 dBm` e poi, se la prova non riesce, i gradini successivi (`gradino R1 (FSK)`, `gradino R2 (FSK)`, `gradino R3 (LoRa)`...).

**Lettura del registro.** Livello sopra -96 dBm e il più veloce «R0», ma poi si vedono R1, R2, R3 e così via: **caso B** (FSK tentato e fallito). Livello sotto -96 dBm: **caso A**.

## Prova da fare (piano P27, [piano-prove-schede-v3.md](piano-prove-schede-v3.md))
Due T3 a un metro con le antenne, `FREQ` uguale, invio di 20 kB e lettura del registro: **si deve vedere R0**. Se si vede lo scivolamento R0 → R1 → R2 → R3, il problema è nel cambio di modo FSK: provare a portare `kGuardS` a 0,5 s per escludere il tempo di riconfigurazione, poi controllare banda di ricezione e lunghezza dei frame FSK.


## Aggiornamento 04/12/2026: ora si vede (OLED, app, registro)

**Il dato che mancava.** Nel log di due T3 vicinissime (RSSI -10 dBm) un invio di testo è finito a **R4** e un secondo a **R6**, cioè su gradini **LoRa**: sulla carta con quel livello il mittente sceglie R0 (FSK 150 kbit/s). Questo è **compatibile con il caso B** descritto sopra (la prova a R0 non riesce e il mittente scende R1, R2, R4...), ma il log non mostrava i passi: **non è una prova**.

**Cosa si vede ora**, per ogni invio, nell'ordine:
- **OLED:** invece di «INVIO» con la sola percentuale compaiono due righe per ogni passo, ciascuno per almeno un secondo: `Cerco il destinatario / HELLO R10 LoRa`, `Misuro il livello / livello -42 dBm`, `Passo a R0 FSK / 150 kbit/s`, `Provo R0 FSK`, `R0 FSK: 8 su 8 / livello -40 dBm` (oppure `R0 FSK: nessuna / risposta, scendo`), poi `Invio a R0 FSK` e `R0 FSK 45%` con la barra.
- **App:** un elenco sotto la barra con gli stessi passi e i dettagli (banda, SF, livello), con l'FSK in evidenza (evento `E_PHASE`, `docs/ble-telefono.md`).
- **Registro** (`LOG` o pulsante dell'app): righe `invio: ...` con le ore.
La lettura è quella del caso A/B: se la prova a R0 dà «nessuna» o «N su 8» sotto il 90%, **si vede a che punto scende**.

**Provato sul PC** (`tests/test_send_phase.cpp`: due SX1278 simulate a -40 dBm negoziano R0 FSK e i passi sono tutti nella coda); **non provato su scheda.**
