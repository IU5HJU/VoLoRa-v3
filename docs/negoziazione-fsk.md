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


## Prime letture su scheda (04/12/2026, due T3 SX1278, livello da -47 a -49 dBm)

Con l'elenco dei passi nell'app e il registro (`invio: ...`) la negoziazione si legge:
- **R0 FSK (150 kbit/s)**: prove da 4 e 5 su 8 ricevute (non regge: serve il 90%, cioè 8 su 8). **R1 FSK (100 kbit/s): 8 su 8, regge** (schermata del 04/12 alle 22:37: l'invio è passato su R1; è il **primo invio su FSK** su schede vere). R2 FSK: 4, 7 su 8.
- **LoRa**: R4 (500 kHz, SF7) 6 e 7 su 8; R5 7 su 8; R6 (250 kHz, SF8) 8 su 8.
- Quindi **l'FSK viene tentato e funziona** (R1), ma ai gradini più veloci si perde **circa 1 PROBE su 8 anche a segnale fortissimo**, e il mittente scende. La perdita cala quando i simboli e il preambolo sono più lunghi (R6 8 su 8): **ipotesi** (non provata) che i frame di una raffica partano uno dietro l'altro senza pausa e il ricevitore non faccia in tempo a rimettersi in ascolto (a 150 kbit/s il preambolo FSK dura 0,1 ms) oppure che il ciclo principale (display, Bluetooth) ritardi il servizio della radio.
- **Strumenti per verificarla** (04/12/2026): `GAP <ms>` imposta una pausa fra i frame di una raffica (di base 6 ms, salvata; `GAP 0` per l'attesa nulla di prima); `STATO` mostra la durata massima di un giro del ciclo principale. Si confronta il numero di PROBE ricevute con `GAP 0`, `6`, `15`.


## Registro del 04/12/2026 alle 23:23-23:25 (due T3, firmware con le fasi): l'FSK si usa

- IZ5FSN → IU5HJU (9 111 byte): HELLO a R10, livello -38 dBm; **R0 FSK 6 su 8, R1 FSK 6 su 8, R2 FSK 8 su 8: «Invio a R2 FSK»**; consegnato al 100% in 13 s.
- IU5HJU → IZ5FSN (4 489 byte): livello -48 dBm; **R0 FSK 7 su 8, R1 FSK 8 su 8: «Invio a R1 FSK»**; 100% in 11 s.
- Il «gradino finale» del riepilogo (R4) è quello a fine invio: dopo aver cominciato su FSK il mittente scende a R4. **Osservazione, non provata:** il **livello letto sui frame FSK** è incoerente (da -45 a -100 dBm per lo stesso collegamento, mentre sui LoRa sta fra -43 e -50): l'RSSI dell'SX1278 in FSK si legge a pacchetto già finito. Se la discesa a R4 dipende da quel livello, si risolve leggendo l'RSSI nel momento giusto.
- **Il blocco a «HELLO R10» di prima (23:00-23:22) è sparito** spegnendo e riaccendendo **tutte e due** le schede (accensione, `POWERON_RESET`). Non è sparito con il riavvio da programma (`CALL`, `MODO`) né spegnendone una sola (IU5HJU alle 23:04). In quel periodo IZ5FSN → IU5HJU funzionava (testo con RSSI -22 dBm) mentre il verso opposto no. **Causa non nota.** Per la prossima volta `STATO` ora stampa gli interrupt della radio: se non crescono mentre l'altra scheda trasmette, il ricevitore è sordo.


## Correzione della lettura dell'RSSI FSK sull'SX1278 (04/12/2026)

**Causa trovata nel codice di RadioLib 7.5.0** (`SX127x::getRSSI`): in FSK il chip non ha un RSSI «del pacchetto», c'è solo il valore istantaneo; la funzione, di base, **rimette la radio in ascolto, legge il registro e la porta in standby** (`startReceive()` + lettura + `standby()`). Il firmware la chiamava dopo ogni frame FSK ricevuto, quindi: (1) il valore era quello del fondo di rumore a pacchetto già finito (da -45 a -100 dBm per lo stesso collegamento); (2) la radio restava **sorda per qualche ms** a ogni frame (un frame FSK a 150 kbit/s dura 3 ms): in una raffica di PROBE il frame successivo poteva perdersi. **Ipotesi, non provata su scheda:** (2) spiega anche le PROBE perse a R0 (6-7 su 8 a segnale fortissimo).

**Cosa fa ora `BoardRadio::service()`** (solo SX1278; sull'SX1262 l'RSSI del pacchetto è giusto): in FSK legge il registro com'è, **senza toccare il modo** (`getRSSI(true, true)`), e come livello usa **l'ultimo letto su un frame LoRa** (il collegamento è lo stesso; HELLO e STATUS ai gradini LoRa lo rinnovano); se non c'è un LoRa degli ultimi 180 s, il valore letto con un minimo (fondo di rumore del gradino + 12 dB, l'SNR che serve a un FSK con CRC giusto). **Effetto atteso:** livelli coerenti nell'elenco dei passi e nel registro, nessuna discesa a R4 dovuta a un livello falso, forse meno PROBE perse. **Limite:** in FSK il livello non si aggiorna da solo; i cambi di distanza durante un trasferimento FSK li vede solo la perdita di frame (e il primo frame LoRa che arriva). **Non provato su scheda.**


## Prova con GAP 15 e preambolo FSK (04/12/2026, due T3, livelli da -18 a -38 dBm)

**GAP 15 ms su entrambe le schede non ha cambiato niente:** R0 FSK 5, 6, 3, 5 su 8; R1 7, 6, 4, 7; R2 8, 7, 6, 8; LoRa R4 sempre 8 su 8. **L'ipotesi «mancata pausa fra i frame» è quindi esclusa** (e quella della lettura dell'RSSI non bastava: prove FSK ancora a 5-7 su 8 dopo la correzione).

**Il dato che indica la causa:** la ricezione migliora con il bit rate più basso (R2 a 50 kbit/s meglio di R1, meglio di R0 a 150), indipendentemente dal livello (anche a -18 dBm). Nel codice di RadioLib 7.5.0 `beginFSK(..., preambleLength)` è in **bit** e il chip lo converte in **byte** (`SX127x::setPreambleLength`: 16 bit = 2 byte). Il firmware usava 16: **un preambolo di 2 byte, esattamente quanto il rivelatore di preambolo dell'SX1278 (2 byte, `PREAMBLE_DETECTOR_2_BYTE`), cioè zero margine**, e meno di quanto il datasheet suggerisce per l'assestamento di AGC e recupero del clock. A 150 kbit/s 2 byte durano 0,1 ms, a 50 kbit/s 0,3 ms: coerente con le prove.

**Correzione:** `kFskPreambleBits = 48` (6 byte) in `radio_board.h`, per SX1278 e SX1262 (+4 byte per frame, circa +0,2 ms a 150 kbit/s). Il preambolo è una scelta di chi trasmette: servono le due schede aggiornate. **Non provato su scheda.**


## Prova del 04/12/2026 alle 10:43-10:45 (preambolo da 6 byte, `GAP 0`, schede vicine): l'FSK si negozia, ma il trasferimento scende a LoRa

- **Negoziazione:** R1 FSK 8 su 8 in 6 invii su 7 (prima era raro); **R0 5-7 su 8, mai 8**; R2 6-8 su 8. L'FSK ora si sceglie quasi sempre (R1, a volte R2).
- **Trasferimento:** `[gradino]` mostra la discesa: `R1 (FSK)` → **dopo circa 1 s** `R2 (FSK)` → `R4 (LoRa)` → `R5`; più volte un tentativo di risalire a `R2 (FSK)` e di nuovo giù. Un invio da 9 111 byte finisce in 8-13 s invece dei 2-3 s che servirebbero a R1. Il trasferimento FSK perde **oltre il 20%** dei frame dati (soglia di discesa) anche se le PROBE a R1 danno 8 su 8.
- **Ipotesi (non provata su scheda): il ridisegno dell'OLED.** `OledDisplay::show` manda 1 kB sull'I2C a 400 kHz: circa 25 ms in cui il ciclo principale non serve la radio. Il FIFO dell'SX1278 tiene **un solo** frame; i frame FSK di una raffica si susseguono ogni 4-6 ms. Mentre la scheda che riceve ridisegna (fino a 4 volte al secondo durante la ricezione) perde quelli che arrivano; i LoRa (frame da 100 ms in su) non ne risentono. Coerente con tutto: PROBE e dati persi anche a -20 dBm, classifica per bit rate, preambolo che aiuta ma non basta.
- **Correzione:** `updateDisplay` **non ridisegna** sui gradini FSK mentre la scheda sta ricevendo o ha ricevuto un frame negli ultimi 0,6 s. L'OLED di chi riceve resta fermo per la durata del trasferimento FSK e si aggiorna subito dopo.
- **Per misurare:** `STATO` mostra la durata massima di un giro del ciclo principale: se vale 25-40 ms durante un invio, l'ipotesi regge. **Non provato su scheda.**


## Prova del 04/12/2026 alle 11:18-11:22 (firmware con il ridisegno dell'OLED sospeso in FSK): i trasferimenti restano su FSK

Registro di IZ5FSN e IU5HJU, schede vicine, `GAP 0`, 9 invii da 9 111 byte:
- **8 invii su 9 finiscono su FSK** (R1 o R2) in **8-15 s**; uno (HELLO R10, resincronizzazione di 33 s) 61 s; uno è sceso a LoRa (R4/R5, 13 s). Prima di oggi nessun trasferimento restava su FSK oltre 1 secondo.
- Il trasferimento **oscilla fra R1 e R2** (`[gradino]` R2 → R1 → R2 ogni 2-3 s): prova a salire e ridiscende. R1 non regge ancora in modo stabile (perdita dei frame dati sopra la soglia del 20%).
- Le PROBE: R1 8 su 8 in 5 casi su 9, R2 8 su 8 in 6 su 9; **R0 4-7 su 8, mai 8**.
- `STATO`: **ciclo massimo 50 ms** su IZ5FSN e 53 ms su IU5HJU, errori radio 0 e 1. Il ciclo si ferma ancora fino a 50 ms: oltre al ridisegno dell'OLED (che nel firmware provato era sospeso solo sul lato che riceve) ci sono altre soste (OLED del lato che invia, stampe sulla seriale, notifiche Bluetooth).
- **Passo successivo (stesso giorno):** il trasferimento I2C dell'OLED (circa 25 ms) gira in **un task a parte sul core 0** in modo Dati (`OledDisplay::startAsync`): il ciclo principale non lo aspetta più, su entrambe le schede, senza dover sospendere l'OLED. Non attivo in modo Voce (la RAM serve alla voce e non c'è FSK). **Non provato su scheda.** Sulla T-Beam l'OLED condivide il bus I2C con il PMU: possibile, raro, un valore di batteria sbagliato se i due accessi si incrociano.


## Prova del 04/12/2026 alle 13:28-13:31 (OLED in un task a parte): 8 invii su 11 su FSK, ma senza vantaggio di velocità

- **8 invii su 11 finiscono su FSK** (R1/R2), 3 scendono a LoRa (R4-R6); prove R1/R2 a 7-8 su 8, **R0 sempre 3-7 su 8**. Il trasferimento oscilla ancora fra R1 e R2.
- **Tempi: 8-9 s** per 9 744 byte su FSK, come sul LoRa R4 (8 s) e meglio solo del LoRa lento (14-22 s a R5-R6). A R2 (50 kbit/s, 38 kbit/s netti) bastano in teoria 2 s: l'FSK non è ancora un vantaggio di velocità.
- **Finestra più grande (32 o 64 frame invece di 16):** ipotizzata come leva (meno scambi di STATUS), **provata nel simulatore del PC** (due SX1278 a -40/-80/-100/-125 dBm, 9 900 byte): **nessun guadagno, anzi più lento** (10,0 s invece di 8,1 s con le schede vicine; 253 s invece di 223 s a -125 dBm). **Non applicata al firmware.** Il tempo fisso per finestra (pause da 0,15 s) non è l'unico limite: il tempo va ripartito prima di toccare il protocollo.
- **Da misurare su schede:** una riga per finestra (frame inviati, ricevuti, perdita, durata) per capire dove vanno i 8 s. Finché non c'è, il guadagno di velocità dell'FSK resta un'ipotesi.


## Perché R0 non regge, a segnale forte: AGC e AFC dell'SX1278 (04/12/2026)

Domanda dell'autore: con le schede sul banco a 2 dBm (lo scenario «ideale») R0 FSK a 150 kbit/s non regge mai (3-7 PROBE su 8), mentre il LoRa dà 8 su 8. **Un indizio nel codice di RadioLib 7.5.0** (`SX127x::beginFSK`):
- imposta **`setAFCAGCTrigger(RADIOLIB_SX127X_RX_TRIGGER_RSSI_INTERRUPT)`**: AGC (e AFC) partono quando il RSSI supera la **soglia RSSI**, che di base vale 0xFF = **-127,5 dBm**: cioè **subito, sul rumore**, appena la radio entra in ascolto. L'AGC fissa il guadagno dell'LNA (**al massimo**, perché c'è solo rumore) e non lo rivede quando arriva il segnale;
- **AFC spento** (`setAFC(false)`).

Con le schede vicine il segnale arriva a -20/-50 dBm: **a guadagno massimo l'LNA va in compressione**. È coerente con i dati: perdite a segnale fortissimo, a tutti i gradini FSK e di più ai più larghi di banda (R0: filtro da 166,7 kHz), mai sul LoRa (l'AGC del LoRa è un altro). Un'ipotesi in più per R0: con la modulazione stretta (150 kbit/s, deviazione 50 kHz, indice 0,67) e senza AFC un errore di frequenza fra i due quarzi (fino a circa 8,7 kHz) pesa di più.

**Correzione:** dopo `beginFSK` (SX1278) si imposta il trigger sul **rivelatore di preambolo** (`RX_TRIGGER_PREAMBLE_DETECT`, la configurazione di riferimento del datasheet per l'FSK in pacchetto) e si **accende l'AFC**. Comando di prova **`FSKAGC <trigger> <afc>`** (trigger 0 nessuno, 1 interrupt RSSI come prima, 6 preambolo, 7 entrambi; afc 0/1; non salvato) per confrontare sul banco senza reinstallare: **`FSKAGC 1 0`** ricrea il comportamento di prima. **Non provato su scheda.**

**Verifica indipendente:** allontanare le schede o mettere 10-20 dB di attenuazione (livello da -50 a -60 dBm): se R0 migliora, è la saturazione.


## Comando GRADINO per le prove sul campo (04/12/2026)
`GRADINO <0-14>` (o `GRADINO R4`, `GRADINO AUTO`) blocca il mittente a un solo gradino, senza salite né discese: vedi `docs/prove-campo-lora-fsk.md`. Provato sul PC; non su schede.


## Prova A/B del 04/12/2026 alle 14:15-14:21: AGC/AFC non è la causa di R0

Firmware `ed8bc11` (trigger AGC/AFC dal preambolo, AFC acceso), schede sul banco, `POWER 2`, `GAP 0`, 9 111-9 413 byte:
- **A (nuovo, di base):** R0 3, 4, 3, 6, 5, 3, 5, 3, 5 su 8 (media 4,1); R1 7, 7, 8, 8, 6, 8, 6, 8; R2 7, 8, 7; LoRa R4 8 su 8. Trasferimenti: partiti su R1/R2 FSK e finiti su LoRa (R4) in 5 casi su 9, su FSK in 4.
- **B (`FSKAGC 1 0`, come RadioLib):** R0 2, 5, 5 su 8; R1 7, 8, 6; R2 8, 7.
- **Nessuna differenza apprezzabile.** L'ipotesi «AGC fissato sul rumore → LNA saturo» **non è confermata**; AGC e AFC restano come impostazione corretta del datasheet, ma **R0 non dipende da lì**. Livelli letti sui frame FSK ora coerenti (-31/-35 dBm, come la misura iniziale).
- Resta anche un `Risincronizzo` di 30 s (14:17:15, passo a R1 senza conferma) che ha portato un invio a 62 s.

**Strumenti nuovi per scoprire la causa (banco, senza protocollo):** `FSKRX <gradino> <secondi>` (una scheda ascolta e conta) e `FSKTX <gradino> <quanti> <pausa ms>` (l'altra manda frame numerati da 32 byte con CRC16): dicono **quanti frame su 100-200 arrivano interi e quali** si perdono (a gruppi? sempre il primo? uno ogni N?), molto meglio di 8 PROBE. `FSKTUNE <filtro kHz|0> <gaussiano 0|3|5|10> <preambolo bit|0>` cambia al volo il filtro di ricezione (di base automatico: 166,7 kHz a R0), il filtro gaussiano del trasmettitore (di base nessuno) e il preambolo (di base 48 bit), per confrontare. Vedi `docs/prove-campo-lora-fsk.md`. **Non provati su scheda.**
