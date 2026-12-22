# MeshCom nel V3 (STUDIO, 17/12/2026; modalità della v2 copiate tal quali)

**Stato:** studio aperto su richiesta dell'autore (IU5HJU). **Decisione del 17/12/2026: le modalità di escursione si copiano tal quali dalla v2 (§6); il resto se ne riparla più tardi.** **Aggiornamento 22/12/2026: l'obiettivo e' ora legato ai messaggi della chat (§9): il formato del messaggio ha il bit «compatibile MeshCom» e l'app la spunta; l'invio sulla rete resta da fare.** **Nessun codice dell'escursione MeshCom scritto, niente provato su schede V3.** Tutto ciò che è «provato» è **della v2** (`third_party/VoLoRa-v2/docs/meshcom-testo.md`, provato in aria l'11/11/2026 con una T3 e un nodo MeshCom). La v2 non si modifica: si legge e si riusa il formato.

## 1. Che cosa c'è nella v2 (letto, non riscritto)
Un'**escursione a tempo** sulla rete di testo a 433,175 MHz. A riposo, dal menu:
1. si sceglie il testo (predefinito, con segnaposti `%C` nominativo, `%M` modo, `%F` frequenza) e il destinatario (gruppo, nominativo-SSID o `*`);
2. la radio **cambia i parametri a caldo**: 433,175 MHz, **SF11, BW250, CR4/6, sync word 0x2B, preambolo 8**; controllo del canale; **un solo invio**;
3. **ascolto** per una finestra (di base 5 min, 30-1800 s): i testi diretti al nominativo-SSID o ai gruppi scelti finiscono nella casella; risposta automatica `ackNNN` a chi chiede conferma; durante l'ascolto **la voce non si sente**;
4. alla scadenza (o con l'uscita anticipata) **rientro da solo** ai parametri di prima, senza riavvio.
- Firma automatica «(Inviato da dispositivo VoLoRa)», massimo 150 caratteri, niente graffe.
- Frame: tipo `:`, ID a 32 bit, flag/salti, percorso, destinatario, testo, HW, MOD, FCS a 16 bit. **Non** si ritrasmettono i frame degli altri.
- Codice della v2: `lib/voicecore/meshcom_frame.h` (133 righe), `text_template.*`, `startMeshcom` in `voice_node.cpp`, `setMeshcom` in `src/radio_lora.cpp`, prove `test_meshcom_frame.cpp`.
- **Non provato nemmeno nella v2:** altre schede, altre zone.

## 2. Che cosa c'è già nel V3 (letto nel codice)
- **Cambio dei parametri LoRa a caldo:** `Radio::setV2(bw, sf, cr, preambolo, sync)` e `setV3()` in `firmware/v3/src/radio_board.h` (nato per i testi V2 del nodo). Cambia solo modulazione e sync word; frequenza dal canale. **Non provato per MeshCom sulla scheda V3.**
- **Testi predeterminati** del mobile (`texts.h`, `tools/testi.py`, `docs/messaggi-v3.md`): si riusano per il corpo del messaggio.
- **Blocchi «la voce vince»** già studiati per il beacon (`docs/posizione-r10-v3.md` §4): PTT, voce in ricezione, nodo sveglio, sessione dati.
- **Manca:** il menu del mobile V3 (`docs/firmware-v3.md` riga 145 «MeshCom: manca»; `docs/pagina-configurazione-v3.md`: «non c'è nel V3»), il codec del frame, la finestra di ascolto, la casella dei testi.

## 3. Proposta di struttura (da approvare, niente è deciso)
1. **Copiare** `meshcom_frame.h` e `text_template` nel firmware V3 (come per l'audio della Heltec: copia dei file della v2, la v2 non si tocca) con le **stesse prove** contro frame veri.
2. **Un solo meccanismo di «escursione»** per tutte le uscite dal canale VoLoRa: **MeshCom** (§8 qui) e **LoRa APRS** (`docs/posizione-r10-v3.md` §8) cambiano parametri, trasmettono, ascoltano e tornano allo stesso modo. Parametri per ciascuna escursione:

| | Frequenza | SF | BW | CR | Sync | Preambolo | Fonte |
|---|---|---|---|---|---|---|---|
| MeshCom | 433,175 MHz (impostabile) | 11 | 250 | 4/6 | 0x2B | 8 | v2, provato 11/11/2026 |
| LoRa APRS | 433,775 MHz (impostabile) | 12 | 125 | 4/5 | 0x12 | 8 | repository di Guzman |

   Regole comuni: stessi blocchi della voce; canale libero; **ritorno garantito** (tempo massimo e uscita anticipata); un solo invio per escursione.
3. **Ascolto:** finestra regolabile; i testi arrivano in una casella (la v2 usa «SMS» in Morse e la busta sul display; nel V3 il modo di avviso va deciso: OLED e/o app).
4. **Comando:** il mobile V3 non ha menu: l'avvio può venire da **comando seriale**, **pagina di configurazione**, **app**. Da decidere quale.

## 4. Decisioni
**Prese (17/12/2026): le modalità della v2 si copiano tal quali** (§6): testi e segnaposti, destinatari di partenza (`22251`, `222`, `*`), ascolto di 5 min (30-1800 s), risposta automatica `ackNNN`, firma, limiti, uscita anticipata, rientro automatico, diagnostica.

**Ancora aperte (se ne riparla più tardi):**
1. **Dove:** solo la mobile (come la v2) o anche il nodo?
2. **Avvio:** il V3 mobile non ha menu (la v2 usa il menu a bordo con il volume lungo): comando seriale, pagina, app o tutti?
3. **Avviso di testo arrivato** nel V3 (la v2: «SMS» in Morse e busta sul display).
4. **Schede:** T3 e T-Beam SX1278 prima; la Heltec SX1262, mai provata nel V3, si include o si rimanda?
5. **Una spunta per escursione** (MeshCom, LoRa APRS) o un solo comando «uscita».

## 5. Prove da fare prima di dire «provato»
- Sul PC: codec del frame contro i frame veri della v2 (riuso dei vettori), blocchi di uscita, ritorno garantito (simulatore delle schede).
- Su scheda V3: cambio a caldo e ritorno con `setV2`/`setV3` (tempo e rientro sul gradino giusto), invio a un nodo MeshCom vero, ricezione di una risposta. **Queste prove non sono fatte.**

## 6. Le modalità della v2, copiate tal quali (fonte: `third_party/VoLoRa-v2/docs/meshcom-testo.md`)
Tutto ciò che segue è **della v2** (provato in aria l'11/11/2026, T3 e nodo MeshCom). Per il V3 **non è provato**.

**Due voci di menu**
- **«MeshCom»:** scegli il testo (volume breve per confermare; in fondo **«(solo ascolto)»**), poi il destinatario fra quelli impostati. Cambia i parametri, controlla il canale, invia **una sola volta**, poi ascolta.
- **«MeshCom ascolto»** (dal 14/11/2026 nella v2): solo ascolto, **senza inviare niente**, per la durata di `MCWINDOW`.
- Display: lettera **T**, «MESHCOM», conto alla rovescia; promemoria «VOL lungo = esci». Il PTT lungo non trasmette («SOLO TESTO»).

**Parametri radio:** 433,175 MHz (impostabile 430,000-440,000), SF11, BW250, CR4/6, sync 0x2B, preambolo 8.

**Impostazioni (comandi della v2)**
| Impostazione | Comando | Note |
|---|---|---|
| Destinatari | `CFG SET MCDEST1 22251` … `MCDEST5` | un gruppo (numero), un nominativo-SSID o `*`; `NONE` svuota; di base `22251`, `222`, `*`; valgono subito |
| SSID | `CFG SET MCSSID 99` | 0-99, 0 = nessuno; nominativo in rete `IU5HJU-99` |
| Ascolto dopo l'invio | `CFG SET MCWINDOW 300` | secondi, 30-1800 |
| Frequenza | `CFG SET FREQMC 433.175` | MHz |
| Lettura | `CFG GET MC`, `CFG GET MCDEST1` | |
Altre stazioni possono usare lo stesso SSID: se ne sceglie uno proprio.

**Firma:** ogni testo porta in coda `(Inviato da dispositivo VoLoRa)`; non si ripete se c'è già; se il testo è lungo si accorcia il testo, non la firma; **150 caratteri** in tutto.

**Testi e segnaposti:** i cinque testi predefiniti; `%C` nominativo, `%M` lettera del modo, `%F` frequenza del profilo, `%%` il segno `%`. Limiti: 150 caratteri dopo la sostituzione, ASCII stampabile, **senza `{` `}`** (`{NNN` in fondo chiede la conferma). In ricezione i caratteri oltre l'ASCII diventano `?`; i testi oltre 150 si tagliano.

**Ricezione:** si leggono testi con FCS giusta e mai visti (memoria di **70 ID**) che sono **diretti a te** (nominativo-SSID o solo nominativo) o di **un gruppo fra i destinatari impostati**. Non si mostrano: testi per altri, a `*`, messaggi di servizio (iniziano con `{`), posizioni, rapporti dei nodi, conferme dei propri testi. Casella con «SMS» in Morse e busta sul display, PTT breve per leggere.

**Conferme:** se chi scrive a te chiede la conferma (`{NNN`), la scheda risponde dopo un attimo con `MITTENTE:ackNNN`; per i gruppi no. La scheda **non** chiede la conferma dei propri testi.

**Regole di escursione:** parte solo a riposo (non durante ricezione, trasmissione o registrazione); serve il nominativo impostato; se l'invio è rifiutato (canale occupato, nessun destinatario, N0CALL) la radio torna subito com'era; **durante l'ascolto la voce non si sente**; risposte dopo la finestra non si sentono; rientro **da solo** ai parametri di prima, senza riavvio; uscita anticipata con il volume lungo (se sta trasmettendo, appena l'invio è finito).

**Diagnostica (seriale 115200):** una riga per ogni frame con l'esito (`MOSTRATO`, `scartato, non e' per noi`, `copia gia' vista`, `messaggio di servizio`, `CONFERMA ackNNN INVIATA`, `FCS sbagliata`, `frame non valido`) e a fine escursione un riepilogo (frame ricevuti, testi, posizioni e rapporti, FCS sbagliata, non validi).

**Formato del frame:** tipo `:` · ID 4 byte (casuale, byte basso per primo) · flag e salti 1 byte (`0x14` = mesh + 4 salti) · percorso `MITTENTE[,NODO...]` fino a `>` · destinatario fino a `:` · testo fino a `0x00` · HW 1 · MOD `0x88` · FCS 2 byte (somma a 16 bit dal tipo a MOD, byte alto per primo). Niente coda facoltativa con la versione del firmware. Un testo di 100 caratteri ≈ 1,2 s in aria (43 B 0,56 s, 58 B 0,71 s, 106 B 1,15 s: coincidono con un nodo vero).

**Uso della rete (dalla v2):** rete di altri radioamatori; la v2 consiglia di accordarsi con chi la gestisce nella zona, usare il proprio nominativo, pochi messaggi brevi, destinatario preciso; un gruppo o `*` viene ripetuto da molti nodi. La scheda non ripete i frame degli altri e trasmette solo quando si sceglie un testo, o per rispondere a una conferma durante l'ascolto.

## 9. I messaggi della chat verso MeshCom (22/12/2026, richiesta dell'autore: obiettivo futuro, base gia' nel formato)
**Obiettivo:** poter mandare **lo stesso messaggio della chat anche sulla rete MeshCom con una spunta**, riusando il lavoro della v2 (§1, §6: escursione a tempo a 433,175 MHz, frame MeshCom, firma, ascolto, `ackNNN`). La scelta sul modo di invio dei testi e' in [messaggi-testo-v3.md](messaggi-testo-v3.md) (§6: il testo corto e' un messaggio autonomo, non una sessione dati).

**Fatto (solo PC, mai su schede):**
- Il frame **MSG** ha il **bit 4 dei flag «modo compatibile MeshCom»**: testo **ASCII stampabile, 1-150 caratteri, senza graffe** (le regole del testo della v2 e di MeshCom), controllato in Python e in C++ con vettori comuni; un frame con la spunta e un accento e' rifiutato.
- L'**app Chat v24** ha la spunta «compatibile MeshCom» sotto la casella del messaggio: rifiuta in anticipo accenti, a capo, graffe e piu' di 150 caratteri. Il messaggio viaggia in VoLoRa con il bit acceso (chi lo riceve lo vede come testo normale).
- Il motore dei messaggi (`msg_engine.h`) e il ponte Bluetooth trasportano il flag.

**NON fatto (in quest'ordine, uno alla volta con l'autore):**
1. Copiare `meshcom_frame.h` e `text_template` dalla v2 nel firmware V3, con le **stesse prove** contro frame veri (la v2 non si tocca).
2. Un solo meccanismo di **escursione** (cambio parametri a caldo, controllo del canale, un invio, ascolto, **ritorno garantito** al gradino di prima), condiviso con LoRa APRS (`posizione-r10-v3.md` §8). Dai log dell'autore il cambio di modem costa ~25-30 ms (+0,10 s di sicurezza) e a R10 la trasmissione blocca il giro 1,3 s: vale anche qui.
3. **Chi trasmette** su MeshCom: la mobile (come la v2), il nodo, o tutti e due; in Voce standard la mobile dovrebbe uscire dalla voce come per il BEACON, con le stesse regole «la voce vince».
4. **Destinatario MeshCom** per un messaggio della chat: nominativo-SSID, gruppo (`22251`, `222`) o `*`; che cosa corrisponde a un CQ.
5. **Firma** «(Inviato da dispositivo VoLoRa)»: si somma ai 150 caratteri o li include?
6. **ACK**: nella v2 `ackNNN` e' risposta a una richiesta; il messaggio VoLoRa ha il suo ACK in aria: come si combinano (nessun ACK VoLoRa verso MeshCom?).
7. **Ricezione** dei testi MeshCom nella chat e nome del mittente.
8. **Prove su schede** con un nodo MeshCom vero (la v2 l'ha provato l'11/11/2026 con una T3).

**Regole ferme:** solo il TESTO. La **voce su MeshCom resta nel repository privato** `voce-su-meshcom`. L'infrastruttura v2 non si modifica.
