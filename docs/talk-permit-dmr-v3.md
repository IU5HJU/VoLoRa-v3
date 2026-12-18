# Studio: «via libera» del nodo alla mobile, in stile DMR (16/12/2026)

**O2 realizzata il 16/12/2026 (vedi §10); il resto resta studio. Niente provato su schede.** I tempi in aria sono calcolati con `frameAirtimeS` (`estimate.h`); i ritardi del nodo vengono dal codice (`voice_repeater.h`, `voice_std.h`). Dove il numero è una stima, c'è scritto.

## 1. La richiesta
Nel DMR il ripetitore dà un **tono di «talk permit»**: l'operatore preme il PTT, aspetta il tono e solo allora parla; sa così che il ripetitore lo ha ricevuto. Per VoLoRa l'autore propone: la mobile manda la **sveglia a R10**, poi manda un **HELLO a R5**; il **nodo risponde** («ti ricevo, stai transitando»); la mobile, che si mette in ascolto per una frazione di secondo, **sa subito e durante la trasmissione se passa dal nodo**. Il tutto sfruttando il ripetitore isofrequenza che c'è già.

## 2. Che cosa c'è già (e che costa zero)
- **Il nodo ripete già ogni frame VOCE** che sente (`relayCopy`), compreso il **pacchetto 0**: lo START piccolo, **22 byte, senza audio**, che la mobile manda subito all'inizio del turno (`docs/voce-standard-v3.md`). La copia ha il flag **RELAYED** e porta lo stesso nominativo.
- **La mobile è già in ascolto fra un pacchetto e l'altro:** dopo ogni trasmissione la radio torna in ricezione. Un pacchetto da 204 byte dura **0,161 s** in aria ogni 0,48 s di voce: restano **0,32 s di pausa**, e in quella pausa il nodo mette la copia.
- **`WakeTracker::onRelayed`** (`mobile_wake.h`) usa già la copia RELAYED per sapere che il nodo è sveglio.
Quindi **il «via libera» esiste già in forma implicita**: il ripetitore che ripete il mio START è il talk permit. Non serve un frame nuovo per saperlo.

## 3. Tre modi di farlo
| | Come funziona | Frame nuovi | Aria in più | Che cosa sa la mobile |
|---|---|---|---|---|
| **O1 — oggi** | Sveglia a R10, attesa fissa di 0,3 s (assestamento), si parla; la conferma è la prima copia RELAYED **durante** il parlato | nessuno | 0 | che il nodo ripete, dopo circa 0,5-0,7 s di parlato |
| **O2 — START come sonda (consigliata)** | Sveglia a R10, poi **lo START-only a R5** (22 B, 0,028 s) fa da sonda; la mobile ascolta **al massimo 0,25 s**: se sente la **copia RELAYED con il proprio nominativo** è il via libera (terzo bip), altrimenti ripete la sveglia (max 2 volte) e poi dice «nodo assente» | nessuno | 0 | che il nodo l'ha ricevuta, **prima** di parlare |
| **O3 — risposta esplicita del nodo** | Come O2, ma il nodo risponde con un frame breve (ACK, 6-8 byte, 0,018 s) che porta anche **RSSI e SNR con cui sente la mobile** e lo stato (tenuta residua) | **uno** (ACK del nodo) | circa 0,03 s a inizio turno | come O2, più la qualità del collegamento col nodo |

## 4. Tempi
Frame a R5: START-only 22 B = **0,028 s**; ACK 8 B = **0,018 s**; HELLO 19 B = **0,026 s**; pacchetto voce 204 B = **0,161 s**. A R10: HELLO «voce» 19 B = **1,319 s**.

| Fase | O1 (oggi) | O2 | O3 |
|---|---|---|---|
| HELLO «voce» a R10 | 1,32 s | 1,32 s | 1,32 s |
| il nodo passa a R5 | 0,15 s (da misurare, M1) | 0,15 s | 0,15 s |
| attesa fissa di assestamento | **0,30 s** (a occhio) | — | — |
| START-only a R5 | — | 0,03 s | 0,03 s |
| ritardo del nodo (elezione 0-0,12 s; 0,02 s se è già il ripetitore del turno) | — | 0-0,12 s | 0-0,12 s |
| copia RELAYED / ACK | — | 0,03 s | 0,02 s |
| **Dalla pressione del PTT al «parla ora»** | **circa 1,6 s** | **circa 1,55-1,7 s** | **circa 1,55-1,7 s** |
**Il ritardo non cambia**: la sonda sostituisce l'attesa fissa, e il bip «parla ora» diventa un fatto invece di una supposizione. In più con O2 e O3 il caso «nodo che non risponde» si scopre dopo **circa 0,3 s** dallo START invece che dopo 0,5-0,7 s di parlato perso (e con O1 la ripetizione della sveglia a metà turno costa 1,3 s di sordità e circa 3 pacchetti di voce).
Se la sveglia si perde: O2 la ripete dopo 0,3 s; il secondo tentativo costa altri 1,32 + 0,2 s e porta l'attesa a circa **3,3 s**. Dopo due tentativi falliti la mobile dice «nodo assente» (bip di errore diverso) e l'operatore decide se parlare comunque (a R5 diretto, senza ripetizione).

## 5. Peso sulla trasmissione
**Aria a R10 (il vero costo):** 1,32 s a ogni primo PTT dopo più di una tenuta (40 s) di silenzio. Con 10 mobili che aprono un QSO ognuna una volta ogni 10 minuti sono circa 22 s ogni 10 minuti, il **3,7 %** del canale a R10, dove stanno anche HELLO e dati. In quel tempo il nodo non sente niente a R10 (è già a R5 appena finita la sveglia).
**Aria a R5:** O2 non aggiunge frame (lo START-only c'è già). O3 aggiunge un ACK da 0,018 s **una volta a inizio turno**: trascurabile, ma ogni frame in più nella pausa di 0,32 s è un rischio di collisione (vedi sotto).
**Durante il parlato:** niente di nuovo. Per ogni pacchetto la mobile trasmette 0,161 s, poi ascolta: la copia del nodo (0,161 s più il suo ritardo) arriva da sola. Con **parità** (un pacchetto ogni 4, +25 % di aria) la pausa si stringe ancora.

## 6. Qualità dell'audio e pacchetti persi
- **La sonda non tocca la voce:** succede prima del primo pacchetto con audio, con il microfono fermo. Nessun pacchetto di voce perso per colpa sua.
- **Il rischio che c'è già, e che non va peggiorato:** la copia del nodo finisce in 0,458 s dall'inizio del pacchetto, e il pacchetto dopo parte a 0,48 s: **22 ms di margine**, «da verificare in aria» (`voce-standard-v3.md`). Se la copia sfora, **copre il pacchetto successivo** della mobile e il nodo non può sentirlo (non riceve mentre trasmette). La conseguenza sull'audio è un buco da 0,48 s ogni volta che succede; la parità ne rifà uno ogni 4. Per questo O3 **non** deve mai mandare un ACK nelle pause del parlato: l'ACK serve solo a inizio turno.
- **Falsi negativi (la copia non si sente e il nodo c'era):** a debole segnale o per collisione. Costo: una sveglia ripetuta inutile (1,32 s a R10). Si limita con al massimo 2 ripetizioni e con la regola «un RELAYED sentito in qualunque momento chiude la ricerca».
- **Falsi positivi (la copia sentita è di un'altra mobile):** si evitano controllando che il **nominativo nella copia sia il mio**. Lo START lo porta.
- **Sveglia sentita da due nodi (stessa zona):** la regola di un ripetitore per turno vale anche per la sonda; il primo che ripete tace l'altro.
- **Mobile sorda a R10 per 1,32 s:** se in quel momento qualcuno parla a R5 la mobile perde la sua voce. Non succede se nessun RELAYED è stato sentito da 40 s (il caso che porta alla sveglia), ma può succedere fra due mobili in voce diretta senza nodo: va accettato.
- **Voce con 10 % di pacchetti persi:** la sonda non cambia i numeri dello studio della portata (`voce-diretta-portata.md`). Il dato nuovo da misurare è la **percentuale di START-only copiati correttamente**, perché è il frame che decide.

## 7. Come lo vede l'operatore (senza aria in più)
- **Prima di parlare:** i tre bip riempiono l'attesa e l'ultimo, che oggi suona a tempo, suonerebbe **alla copia RELAYED**: «parla ora» = il nodo ti ha ricevuto.
- **Durante il parlato:** sull'OLED una spia «NODO» che si accende a ogni copia sentita e si spegne se mancano due copie di fila. **Niente bip mentre si parla** (entrerebbe nel microfono).
- **Al rilascio del PTT:** un **«roger beep»** come i ripetitori: salita = «sei passato dal nodo», discesa = «non ti ha ripetuto, sei andato solo in diretta». Nessun frame.

## 8. Consiglio
**O2**: nessun frame nuovo, nessun ritardo in più, il «via libera» diventa un fatto e la mobile scopre in 0,3 s se il nodo c'è. **O3** si aggiunge solo se serve davvero sapere **con che livello** il nodo sente la mobile (rapporto RSSI/SNR a inizio turno): è un frame nuovo e cambia il protocollo, quindi solo dopo le misure.

## 9. Misure da fare prima
1. **M1:** commutazione R10 → R5 del nodo e RX → TX della mobile (oggi 0,15 s è un modello).
2. **Ritardo reale della copia dello START-only** (elezione 0-0,12 s) e quanto spesso arriva entro 0,25 s.
3. **Percentuale di START-only copiati** a vari livelli (−60, −90, −110 dBm).
4. **I 22 ms di margine** fra la copia e il pacchetto dopo, in aria (il rischio già noto).
5. **Quante mobili in zona** fanno crescere le sveglie a R10 (il 3,7 % del punto 5 è un calcolo).

## 10. O2 realizzata (16/12/2026, richiesta dell'autore: solo durante la sveglia, non nelle trasmissioni normali a R5)
- **Sequenza** (`voice_direct_board.h`, `mobile_wake.h`): sveglia HELLO R10 (la trasmissione parte senza bloccare) con **due bip** (500 e 700 Hz, a 0 e a metà attesa); fine HELLO, radio a R5, assestamento 200 ms; **START-only a R5** come sonda; la mobile ascolta **0,3 s**: se sente la **copia RELAYED con il proprio nominativo e seq 0** suona il **terzo bip (900 Hz)**, lo schermo dice «PARLA ORA», 100 ms di quiete e il microfono riparte. Il microfono resta fermo fino al via libera (i bip non entrano).
- **Nodo che non risponde:** dopo 0,3 s la sveglia si **ripete una volta** (stesso PTT, nuovo START); se ancora niente: **bip di fallimento (1000 Hz, 400 ms dal 18/12/2026; prima 200 Hz «grave», non si sentiva in auto)**, schermo «NODO NON RISPONDE», il turno prosegue **in diretta** (a R5, senza ripetizione). Per **30 s** il nodo si dà per assente: i PTT seguenti non perdono 3-4 s (`WakeTracker::onWakeFailed`); un RELAYED o un BEACON del nodo lo riportano fra i presenti.
- **Solo durante la sveglia:** la sonda si arma solo se in quel turno è partita una sveglia (`wakeMicOff_`); nelle trasmissioni normali a R5 non cambia niente.
- **Tempi attesi:** nodo che risponde, via libera a circa 1,6 s dal PTT; nodo che non risponde, bip grave a circa 3,6 s (modello, non misurato).
- **Prova da banco:** `VBIP` (nodo che riceve), `VBIP GRAVE` (nodo che non riceve), `VBIP f1 f2 f3 [durata] [guardia] [assestamento] [grave Hz] [grave ms]`.
- **Provato sul PC:** `PermitProbe` e `WakeTracker::absent` in `tests/test_mobile_wake.cpp` (37 controlli). **Non provato:** tutto il gioco con la radio e il nodo veri (`voice_direct_board.h` si compila solo in CI).

## 11. Senza la spunta «Ripetitore isofrequenza» (controllo del 16/12/2026)
**Problema trovato:** con la ripetizione radio → radio spenta (`setRelay(false)`) il nodo **non manda nessuna copia RELAYED**: la sonda dello START non avrebbe mai avuto risposta, e la mobile avrebbe detto «NODO NON RISPONDE» (e rifatto la sveglia a ogni PTT) anche con il nodo che riceveva benissimo e portava la voce al reflector.
**Correzioni:**
- **Via libera anche senza ripetizione:** `Repeater::permitCopy` ripete **una sola volta** lo START-only (22 byte, nessun audio, seq 0) con RELAYED, anche a ripetizione spenta (circa 0,03 s di aria). L'audio non si ripete. Non conta come turno ripetuto (niente identificazione, niente «proprietà» del turno). Chi sente solo il nodo vede un turno con il nominativo e senza audio, che si chiude per silenzio.
- **La mobile rinnova da sola la tenuta:** con la ripetizione spenta non arrivano copie dei pacchetti, quindi `WakeTracker::onOwnVoice` rinnova la convinzione «nodo sveglio» a ogni pacchetto trasmesso (il nodo rinnova la sua tenuta a ogni pacchetto che sente). Senza, la mobile rifaceva una sveglia inutile al PTT successivo.
**Per il resto la logica regge senza la spunta:** sveglia, tenuta, BEACON «torno a R10», ABORT per voce e BEACON dell'ora dipendono dal nominativo e dal ripetitore della voce (sempre attivo), non dalla ripetizione. **Provato sul PC:** `test_voice_repeater.cpp` (caso 18b: una copia dello START, nessuna dell'audio) e `test_mobile_wake.cpp`. Non provato su schede.

## 12. Prima prova su schede e il caso del nodo riavviato (16/12/2026)
**Log del nodo + cattura SDR, orologi allineati.** Con la ripetizione accesa (16:43:58-16:44:39) e poi spenta (dopo 16:44:42) il nodo **non ha sentito nessuna sveglia né voce** (`frame sentiti dalla stazione 0`), mentre l'SDR vede due turni della mobile a R5.
**Causa più probabile (dal codice, non provata):** il nodo si era appena **riavviato** (la pagina riavvia a ogni salvataggio) e stava a riposo a R10, ma la mobile **credeva il nodo ancora sveglio**: aveva avuto il via libera alle 16:42:46 e, parlando, ne rinnovava la convinzione a ogni pacchetto (`onOwnVoice`, aggiunta per la ripetizione spenta). Quindi non mandava la sveglia, e parlava a un nodo che dormiva.
**Correzioni (16/12/2026):**
- **Il nodo, dopo ogni avvio, manda il BEACON «torno a R10» a R5, due volte** (3 s e 8 s dopo l'accensione): le mobili in ascolto a R5 si accorgono che il nodo dorme e al PTT successivo lo svegliano (`RestMachine::announceBoot`).
- **La propria voce non allunga più la convinzione all'infinito:** vale al massimo 120 s dall'ultima conferma del nodo (copia o via libera), poi la mobile rifà la sveglia (`WakeTracker::kOwnVoiceMaxS`).
**Resta aperto:** con la ripetizione spenta la mobile non ha nessuna conferma **durante** il turno (le copie dell'audio non ci sono): se il nodo esce di portata a metà turno non se ne accorge. Con la ripetizione accesa, una spia «NODO» sull'OLED (punto 5 delle cose da fare) lo mostrerebbe.

## 13. Prima prova riuscita su schede, con la ripetizione accesa (16/12/2026, 17:05-17:06)
**Log dell'autore, mobile 67c81a1 e nodo con la ripetizione isofrequenza accesa, mobile fuori dalla stanza del nodo (RSSI −57 dBm sulla copia).**
- **Sveglia e via libera:** `SVEGLIA del nodo: HELLO R10 «voce» 19 byte trasmesso (1319 ms in aria)` → `START mandato a R5: ascolto la copia` → `il nodo e' SVEGLIO` → **`VIA LIBERA: il nodo ha ripetuto il mio START (tentativo 1)`**, tutto nello stesso secondo (17:06:03); sul nodo `SVEGLIA: passo a R5 (tenuta 40 s)` alla stessa ora. **I 1319 ms misurati dalla scheda coincidono con il calcolo (1,319 s).**
- **Ripetizione:** `sentiti in aria` = `ripetuti in aria` a ogni riga (1/1, 7/7, 17/17, 22/22): **ogni pacchetto è stato ripetuto**.
- **Secondo PTT dopo 7 s (17:06:10):** **nessuna sveglia** (il nodo era ancora sveglio) e 22 pacchetti ripetuti su 22: la tenuta funziona.
- **Difetto trovato:** al rilascio del PTT la mobile **riascoltava per un attimo la propria voce** (e scriveva `sento IU5HJU … l'ultimo da chiamare in voce diretta`): la copia del nodo dell'ultimo pacchetto arriva dopo il rilascio, quando la sessione non sta più trasmettendo, e veniva presa per un turno nuovo. **Corretto:** le copie ripetute nei 1,5 s dopo la mia ultima trasmissione, e ogni frame col mio nominativo, si scartano (`kOwnEchoS`, `voice_direct.h`; provato nel simulatore con la mobile che non riascolta più). Effetto collaterale accettato: una copia RELAYED di un'altra stazione che arrivi entro 1,5 s dal mio rilascio e per la quale non si stia già ascoltando non si riascolta (si ascolta comunque l'originale, se c'è).
- **Qualità della ripetizione:** i contatori dicono che il nodo la fa; la **bontà dell'audio** si giudica con una **terza stazione** che ascolta solo il nodo (non con la mobile che trasmette).
