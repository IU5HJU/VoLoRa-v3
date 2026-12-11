# Guida per chi realizza un nodo VoLoRa V3

> **Nota del 08/12/2026 — la voce V2 è abbandonata nel firmware V3.** Il dialogo con la mobile (sezione 3 e 4) usa i testi V3 (TESTO 14/12) quando il ripetitore è acceso; la sezione 14 descrive il ripetitore. Vedi [voce-standard-v3.md](voce-standard-v3.md) (voce standard, voce diretta, ripetitore del nodo) e [compatibilita-v2.md](compatibilita-v2.md). Quello che segue, dove parla della voce V2, è **storico**.


*Stato: 06/12/2026. Il progetto è uno **studio**. Questa guida raccoglie in un posto solo la logica del nodo decisa dall'autore (IU5HJU) e dice per ogni parte **che cosa è provato**: «PC» = provato sul PC con simulatori e prove automatiche; «scheda» = provato su una scheda vera. **Oggi nessuna parte del nodo è provata su una scheda**: il nodo `nodo_t3` compila in CI e misura la T3, ma non è mai stato eseguito in aria. Il registro completo delle decisioni è in [roadmap-nodo-v3.md](roadmap-nodo-v3.md); la configurazione hardware in [configurazione-nodo.md](configurazione-nodo.md).*

## 1. Che cos'è il nodo e che cosa non è
- Un **firmware a parte** (`nodo_t3`, `firmware/v3/src/main_nodo.cpp`) per la **T3 V1.6.1** con microSD. Il nucleo C++ è condiviso con la mobile (header-only, `firmware/v3/src/`).
- **L'infrastruttura v2 non si modifica** ([compatibilita-v2.md](compatibilita-v2.md)). Il nodo V3 **parla V2 per la voce in tempo reale a 3200** e V3 solo per messaggio vocale, testo e oggetti (immagini, dati). Una stazione v2 non vede differenze.
- Il nodo **conserva gli oggetti** (store-and-forward) perché la mobile non ha memoria: il buffer della mobile è il telefono.
- **Nome nel V3: suffisso «/N», sempre e in automatico** (`IU5HJU/N`): il nominativo compatto dei frame è di 8 caratteri al massimo, «IU5HJU-ND» non entra. Chi configura il nodo scrive solo il proprio nominativo (`CALL IU5HJU`) e il firmware aggiunge «/N»; se lo scrive già (`CALL IU5HJU/N`) non si raddoppia; il nodo non può chiamarsi in nessun altro modo. La base ha da 3 a 6 lettere o cifre: un nominativo di 7 caratteri o con un altro suffisso (`/P`) viene rifiutato con un messaggio, perché con «/N» supererebbe gli 8 caratteri dei frame (`makeNodeCall` in `node_shell.h`, provata sul PC). Un valore salvato da una versione precedente viene riportato alla forma «…/N» all'avvio. Nominativo, rapporto e posizione si trasmettono sempre (regola ferma del progetto).

## 2. La microSD: preparazione e gestione
**Risposta breve: la scheda va formattata FAT32 prima, su un PC; tutto il resto lo prepara il firmware.**

| Chi | Che cosa |
|---|---|
| **Tu, una volta, su un PC** | **Formatti la microSD in FAT32.** Il firmware non formatta mai: la libreria `SD` di Arduino legge solo FAT16/FAT32, e un formato automatico cancellerebbe per errore una scheda con dati. Le schede **sopra i 32 GB** vengono vendute **exFAT** e Windows non le formatta FAT32 dal menu: usa uno strumento apposito (`mkfs.vfat -F 32` su Linux, «guiformat» su Windows) oppure una scheda **da 4 a 32 GB**. Va bene una scheda di classe 10 o migliore. Non serve copiare nulla. |
| **Il firmware, da solo al primo avvio (o con `OTAPREPARA`)** | controlla che la scheda sia abbastanza grande (**almeno 12 MB**: sotto, il nodo lavora senza SD e lo dice), crea le cartelle `/ota` e `/oggetti` e **riserva il file `/ota/staging.bin` da 4 MB** (scrive 0xFF, può richiedere diversi secondi). Se l'area c'è già, non rifà nulla. |
| **Il firmware, in funzionamento** | scrive e cancella gli oggetti in `/oggetti`, tiene l'indice, applica scadenza e quote (§3). Se la scheda non risponde, il log dice «NESSUNA scheda (inserita? FAT32?)». |

**Preparazione automatica (06/12/2026, decisa dall'autore):** all'avvio il nodo prova la SD (`autoPrepareSd`, `main_nodo.cpp`): senza scheda o sotto i 12 MB lavora senza archivio e lo scrive nel log; con una scheda valida e **area OTA assente o incompleta** (primo avvio con quella scheda) crea da solo `/ota`, `/oggetti` e `staging.bin`; se l'area c'è già non fa nulla. La scelta fra i quattro casi è logica pura provata sul PC (`prepNeeded` in `sd_layout.h`, `test_node_responder`). Il comando `OTAPREPARA` resta per rifarla a mano. **Mai eseguito su una scheda:** `SD.begin`, `SDTEST`, `OTAPREPARA`, `STATO` compilano in CI, la prima misura su T3 è nel piano di prova.

Organizzazione (`firmware/v3/src/sd_layout.h`):
```
/ota/staging.bin   4 MB riservati all'aggiornamento (mai usati dagli oggetti)
/ota/stato         (da fare) versione, lunghezza e CRC di ciò che c'è nell'appoggio
/oggetti/          un file per oggetto, più un indice (da fare)
```
**Spazio dell'archivio = SD − 4 MB riservati** (`archiveFree`). Un oggetto non può mai prendere lo spazio del firmware.

## 3. Che cosa fa il nodo con un oggetto
**Accettazione** (`node_responder.h`, PC, 53 controlli):
1. La mobile mittente manda in voce V2 un testo «V3 A>B IMG 38KB» (dialogo di `data_request.h`). Il nodo risponde **SÌ** se: la SD ha spazio per l'oggetto (più 1 MB di riserva), il tipo è ammesso, non c'è un'altra sessione aperta e il mittente non ha superato la sua quota. Altrimenti **NO con motivo**: PIENO, OCCUPATO, GRANDE (oltre 64 kB), TIPO.
2. **Una richiesta per volta:** la seconda riceve NO OCCUPATO e la rifà dopo. **2 minuti** di attesa dopo il SÌ. Se la richiesta si perde la mobile **la ripete una volta dopo 8 s**; il nodo rimanda il SÌ senza contare due accettazioni.
3. **Quota per mittente: al massimo il 25 % dell'archivio** per un nominativo (NO PIENO oltre). La quota si libera quando l'oggetto è consegnato, scade o viene cancellato.
4. Le richieste di voce diretta o di voce V3 si **ignorano**.

**CQ di immagini (decisione del 06/12/2026): il nodo non è un archivio.** Il CQ è per chi è in ascolto in quel momento: il nodo lo aiuta a consegnare (copertura, terminali nascosti, slot da partecipante) ma **non lo conserva sulla SD, non lo ripete in differita e non occupa il canale dopo la consegna**; le mobili si possono spostare dopo la negoziazione. La conservazione e i ritentativi a scalare valgono solo per gli oggetti con destinatario nominato (§5). **Come aiuta (deciso il 06/12/2026):** è partecipante con il suo slot e **ritrasmette nello slot dei mancanti** i pezzi che le mobili deboli o nascoste non hanno; **smette appena tutti i partecipanti dell'OFFER hanno tutto o sono usciti**; **chi arriva dopo è ignorato**; il **gradino si può solo abbassare**. Già nel codice (PC): nessuna quota riservata e nessuna dipendenza dalla SD (`handleCq`); **da scrivere**: la ritrasmissione dei mancanti. I casi di prova sono in [prove-cq-nodo-v3.md](prove-cq-nodo-v3.md).

**Cancellazione:** scadenza **7 giorni**; se la SD si riempie prima, si cancella il **più vecchio già consegnato**, poi il **più vecchio**, e lo si scrive nel registro.

**Segnalazione ai vicini:** ogni 10 minuti il nodo manda nel suo ID V2 un testo «V3 NODO>NODO RICH» (le stazioni v2 lo vedono come un normale testo).

## 4. Voce e dati sulla stessa radio (arbitro)
- **La voce ha sempre la precedenza** e non si interrompe mai. I dati aspettano la fine dell'over.
- **Politica di partenza: «solo su richiesta»**: nessuna finestra periodica e nessun beacon V3; il nodo sta in voce e passa ai dati solo dopo il dialogo del §3. Il sysop può scegliere «solo finestre» o «entrambe».
- **Finestre dati (se attive):** 10 s ogni 60 s, **solo dopo 30 s di silenzio** della voce; sessioni lunghe a blocchi di **20 s di dati e 5 s di ascolto voce**. Annuncio nel **BEACON da 18 byte** (byte 16: secondi alla prossima finestra, 255 = sempre aperto; byte 17: durata). La mobile calcola da sola la prossima finestra se l'ultimo beacon è recente (meno di tre cadenze).
- **Seconda radio opzionale** per i nodi con molto traffico.
- Stato: logica e simulatore sul **PC** (`node_window.h`, `tools/sim_arbitro.py`); il **guscio del nodo** che riceve i testi V2 dal ricevitore della voce, trasmette la risposta, passa ai dati e torna **non c'è ancora**. I tempi della radio sono un modello: nessuna misura su schede.

## 5. Il percorso di un oggetto (mobile A → nodo NA → nodo NB → mobile B)
1. A passa in modo Dati e manda l'oggetto **al suo nodo** NA con il nominativo del destinatario finale nell'OFFER; NA lo **conserva sulla SD**.
2. **Con Internet:** NA lo manda al **reflector V3** (`REFL_INOLTRO`), che conosce il nodo che ha sentito B per ultimo (`REFL_ANNUNCIO`, scadenza 10 minuti) e lo inoltra a NB. **Senza Internet:** i due nodi provano fra loro con il protocollo V3 (mesh, ripetitori, GRUPPO) e, se in ottima copertura, anche a 2,4 GHz (dorsale).
3. NB, quando ha l'oggetto, **avvisa B in voce V2**: «V3 IU5HJU/N>IK5PWR IMG 38KB IU5HJU» (richiesta iniziata dal nodo, con «da IU5HJU»). **PTT = SÌ**: B passa in Dati e scarica subito dal nodo (negoziando il gradino come in ogni invio di immagini). **Volume = NO:** B resta in voce, l'oggetto aspetta e **B è riavvisata dopo 10 minuti**.
4. B può anche **chiedere al nodo** ciò che ha per lei, in qualunque momento.
5. A scaricamento riuscito NB lo comunica a NA, che **avvisa A** con un testo V2 **«consegnato a IK5PWR»** e, se il telefono è collegato, con un evento nell'app. Se l'oggetto scade, avviso di scadenza.
6. Senza Internet, **ogni nodo ricorda chi ha sentito** (rubrica dei sentiti con l'ora dell'ultimo ascolto; RAM, poi salvata sulla SD).

### Invio via nodo (campo VIA dell'app, 06/12/2026): NET acceso o spento
La mobile che sa di essere sotto la copertura di un nodo (per esempio il suo nodo di casa) scrive il nominativo del nodo nel campo **VIA** dell'app. La scheda manda HELLO e OFFER al nodo (opzione 5) e mette il destinatario scelto, `CQ` o un nominativo, nell'OFFER come **destinatario finale (opzione 10)**. **Casella NET** (accesa di partenza, visibile solo con un VIA): con NET **spento** l'oggetto è «solo radio» (opzione 11 = 1 nell'OFFER): il nodo lo tenta soltanto per radio, anche se è collegato a Internet; con NET **acceso** lo instrada via reflector quando è online, altrimenti per radio. Il nodo **memorizza** l'oggetto e poi: a un **nominativo** lo consegna come da §5 (reflector o radio, ritentativi a scalare, avviso, conferma, scadenza 7 giorni); a **CQ** lo trasmette **una volta** a chi è in ascolto e lo cancella, senza ripetizioni in differita. Realizzato sul PC: campo e frame (`telefono.html`, `live_bridge.h`, `frames.h`, `img_proto.h`, `tools/ble_bridge.py`), simulatore (`tools/sim_cq_nodo.py`). **Fatto sul PC il 06/12/2026:** la logica (`firmware/v3/src/node_store.h`: `Store` con i ritentativi a scalare, gli eventi, la conferma, la scadenza e il CQ una sola volta; `CqAlly` con la ripetizione dei mancanti) e la lettura dell'opzione 10 nel ricevitore (`Receiver::finalCall`). **Guscio (06/12/2026):** `firmware/v3/src/node_shell.h` mette insieme risponditore, archivio e dialogo in voce; vedi §9. **Da fare:** le porte vere.

### Regola dei ritentativi fra nodi (decisa il 06/12/2026)
- **Subito**, poi **6 tentativi ogni 10 minuti**, poi intervalli **raddoppiati** (20, 40, 80, 160, 320, 640 minuti), poi **uno ogni 24 ore**, fino alla scadenza di 7 giorni: **18 tentativi in tutto**, non 1009.
- **Tentativo immediato sugli eventi:** torna Internet; il destinatario si fa sentire dal nodo; un altro nodo segnala che il destinatario è da lui. Per gli eventi diversi dal ritorno di Internet, un tentativo solo se dall'ultimo è passata **almeno metà dell'intervallo corrente** (mai meno di 10 minuti): i transiti frequenti non producono raffiche.
- **Sapere cosa aspettarsi** (modello `tools/sim_percorso.py`, nessuna misura su schede): con Internet o radio fra i nodi la consegna avviene in minuti (mediana 23-29 min con la destinataria che transita 2 volte all'ora); con Internet giù 3 giorni la mediana è 3,0 giorni con il tentativo al ritorno e 3,8 senza; se i nodi non si sentono e la destinataria non passa mai sotto il nodo mittente **nessuna regola consegna**, serve un transito.

## 6. Comandi del sysop (Sysop)
- **Un solo formato firmato per tre strade** (radio, rete, Bluetooth con l'app): lo stesso della v2 (modo 5, HMAC-SHA256, contatore). **Una chiave per nodo**, la stessa per tutti i comandi. La verifica la fa `SysopAuth` della v2.
- Codici **1-7** della v2 (`RepeaterControl`, invariati); codici nuovi: **8 AGGIORNA** (parametro = versione; attiva l'immagine già nell'appoggio OTA se è valida), **9 RUOLO** (0 pappagallo, 1 gateway), **10 APRS** (minuti, 0 = spento, di partenza 15), **11 STATO SD** (flag SD, area OTA, immagine valida, MB liberi). Risposta nel formato della v2. Un nodo v2 vede 8-11 come «codice sconosciuto».
- Il file del firmware **non** passa dentro il comando: arriva come **oggetto V3** (pezzi con CRC e ripresa) nell'appoggio `/ota/staging.bin`, viene **verificato (lunghezza e CRC)** e poi attivato; se il nuovo non parte si torna alla versione precedente; **un nodo per volta**.
- Stato: logica dei codici 8-11 e firma lato app sul **PC** (`node_sysop.h`, `site/sysop.js`, vettori generati dal codice della v2). **Da fare:** il guscio che collega `SysopAuth`, `NodeControl`, `RepeaterControl`, la risposta firmata, il riavvio nell'immagine OTA e la verifica dell'immagine (`stagedValid`).

## 7. Ruoli di rete e APRS
- **Gateway** (con Internet): inoltra al reflector. **Pappagallo** (senza Internet o reflector): ripete e conserva sulla SD gli oggetti da consegnare; quando la rete torna, il nodo torna gateway e li inoltra.
- **APRS** (da fare, nessun codice): il nodo manda la propria posizione ogni **15 minuti** con Internet (30 via LoRa APRS senza), simbolo di digipeater, commento «VoLoRa V3 nodo». Canali in ordine: Wi-Fi, LoRa APRS, MeshCom, poi ritorno su VoLoRa (finestra fuori frequenza solo a canale libero). Il nodo fa da **iGate delle mobili**: una mobile che si è mossa di **più di 50 m** dall'ultima posizione inoltrata va su APRS a ogni over, altrimenti ogni 10 minuti; **tetto 30 pacchetti ogni 10 minuti** per nodo (impostabile).
- **2,4 GHz** (da fare): dorsale fra nodi e accesso per le mobili a cortissima distanza; **un canale fisso per rete** (2400-2450 MHz, impostabile) e **turni dall'orologio comune dei beacon**. Frequenze e potenza: solo limiti tecnici ([regole-radioamatoriali.md](regole-radioamatoriali.md)).

## 8. Che cosa c'è e che cosa manca
| Parte | PC | scheda |
|---|---|---|
| Risponditore, quota, dialogo in voce V2 | sì | no |
| Beacon da 18 byte, conto della finestra, arbitro | sì | no |
| Codici Sysop 8-11 e firma lato app | sì | no |
| Simulatore del percorso e dei ritentativi | sì | no |
| Campo VIA dell'app, opzione 10, simulatore del CQ con il nodo | sì | no |
| Logica del nodo: archivio con ritentativi a scalare, eventi, conferma, scadenza, CQ una sola volta, nodo alleato nel CQ (`node_store.h`, 36 controlli) e lettura dell'opzione 10 (`Receiver::finalCall`) | sì | no |
| Guscio del nodo (`node_shell.h`: risponditore + archivio + dialogo in voce, una cosa per volta, voce sempre in precedenza; porte `Ports` per radio, SD e rete; 38 controlli con due nodi, reflector e mobili finti) | sì | no |
| `main_nodo.cpp` con le porte del BANCO (SD vera, comandi `TESTO`, `SENTITO`, `OGGETTO`, `RETE`, `ESITO`, `AVVISO`, `NODO`) | compila in CI | **mai eseguito** |
| Porte vere: testi V2 in voce, sessioni dati dalla SD (Station con la SD come sorgente), client del reflector (`REFL_INOLTRO`), inoltro per radio all'altro nodo, avviso «consegnato» fra nodi | — | da fare |
| Reflector C++ (patch sulla v2) | sì | no |
| Scheletro `nodo_t3` (MISURA, SDTEST, OTAPREPARA, STATO; preparazione automatica della SD al primo avvio) | compila in CI; scelta dei casi sul PC | **mai eseguito** |
| Guscio del nodo (radio voce/dati, SD, Sysop, reflector) | — | da fare |
| Archivio e indice su SD, rubrica dei sentiti, casella, richiesta iniziata dal nodo, conferma | — | da fare |
| OTA vero e proprio, APRS, 2,4 GHz | — | da fare |

**Ordine consigliato per chi comincia:** (1) FAT32 sulla SD, poi sulla T3 il primo avvio (prepara da solo l'area OTA: controlla il log `[sd]`), `MISURA`, `SDTEST` e `STATO`, per avere i numeri veri di memoria e velocità; (2) archivio e indice; (3) guscio radio con il risponditore; (4) lato reflector; (5) ritentativi e conferma; (6) OTA e Sysop; (7) APRS e 2,4 GHz. Riscrivere qui ciò che le misure smentiscono.

## 9. Il guscio del nodo (`node_shell.h`) e come provarlo
**Che cosa fa.** Il guscio è la logica che decide, a ogni giro, che cosa fa il nodo; fa **una cosa per volta** (la radio è una) e **la voce ha sempre la precedenza**: ogni testo V2 parte solo con la voce libera.
- **Risponde in voce** alle richieste (SÌ/NO con motivo, una per volta, quota, 2 minuti di attesa), si segnala ogni 10 minuti e passa ai dati solo dopo il SÌ; mentre fa altro risponde **NO OCCUPATO**.
- **Riceve un oggetto** da una mobile (con il destinatario finale dell'opzione 10) o dall'altro nodo (*inbound*, rete o radio): lo mette nell'archivio; se la SD è piena cancella prima il già consegnato, poi il più vecchio; un oggetto senza destinatario finale (o per il nodo stesso) non viene inoltrato.
- **Ritentativi a scalare** (§5): per ogni tentativo, se la destinataria è sotto il nodo (rubrica dei sentiti, 10 minuti) **la avvisa in voce** con «V3 IU5HJU/N>IK5PWR IMG 38KB IU5HJU» (richiesta del nodo con il mittente originale, `encodeRequestFrom`): **SÌ** → l'oggetto parte dalla SD alla destinataria; **NO** → riavviso dopo 10 minuti; nessuna risposta → il tentativo finisce e il prossimo è in calendario. Se la destinataria non è sotto il nodo e l'oggetto non è arrivato dalla rete, lo **inoltra**: al reflector se c'è Internet, altrimenti per radio all'altro nodo; se l'altro nodo lo prende, il nodo smette di ritentare e aspetta l'avviso di consegna fino alla scadenza.
- **Consegna**: un oggetto arrivato dalla rete e consegnato **avvisa l'altro nodo** (`notifyDelivered`) e si cancella; il nodo di origine, ricevuto l'avviso e **risentito il mittente**, gli manda il testo V2 «IU5HJU: consegnato a IK5PWR» (o «scaduto per IK5PWR» dopo 7 giorni) e libera l'archivio e la quota.
- **CQ via nodo**: avviso in voce «V3 IU5HJU/N>CQ IMG 38KB 20S», dopo 20 secondi **una sola trasmissione**, poi l'oggetto si cancella (e se il nodo è occupato oltre 5 minuti non si fa).
- **Tempi massimi** (se una porta non risponde il nodo non si blocca): inoltro 2 minuti, trasmissione dati mezz'ora.

**Le porte (`Ports`).** Il guscio non tocca l'hardware: chiede al firmware di trasmettere un testo V2, ascoltare i dati, trasmettere un oggetto dalla SD, inoltrare, cancellare un file, leggere lo spazio libero. Un'operazione lunga si avvia e se ne chiede l'esito (`Res::Pending/Ok/Fail`). Chi collega il nodo alla radio vera scrive **queste porte**: il resto è già provato.

**Autotest `PROVA` (06/12/2026).** Con la SD FAT32 inserita il comando `PROVA` esegue da solo, a tempo virtuale e con la SD vera, 13 controlli sui percorsi del guscio (richiesta e SÌ, oggetto in archivio, inoltro via rete, avviso di consegna e «consegnato a …», ritentativi a scalare senza rete, CQ una volta, nodo di destinazione che avvisa la destinataria, NET spento = solo radio, archivio pieno) e stampa `ok` o `FALLITO` per ciascuno, poi **memoria e tempi** (`[prova] N controlli, M falliti, … Guscio: … byte … Heap libero prima/ora/minimo/blocco massimo`). Lo stesso codice gira anche sul PC (`tests/test_node_selftest.cpp`). **Mandare le righe `[misura]`, `[sd]` e `[prova]`** per capire se la memoria regge. Procedura: installare `nodo_t3` dalla pagina del firmware V3 (voce «NODO T3»), seriale a 115200, poi `CALL IU5HJU`, `MISURA`, `SDTEST`, `STATO`, `PROVA` (e prima, se la SD è nuova, il primo avvio prepara da solo l'area OTA).

**Come provarlo a mano, con la sola T3 e la SD.** Il firmware `nodo_t3` ha le porte del **banco**: la SD è vera (gli oggetti sono file `/oggetti/<id>.bin`), le operazioni di radio e rete scrivono sulla seriale e aspettano il comando `ESITO OK|FAIL`. Comandi (seriale a 115200, dopo `CALL IU5HJU`): `OGGETTO <da> <a> <byte> [rete]` (un oggetto arriva; `a` = destinatario finale, `CQ` o un nominativo; `rete` = dall'altro nodo), `SENTITO <nominativo>` (una mobile si fa sentire), `TESTO <testo V2>` (un testo sentito, per esempio la risposta «V3 IK5PWR>IU5HJU/N SI»), `RETE ON|OFF`, `ESITO OK|FAIL`, `AVVISO <da> <a>` (l'altro nodo dice «consegnato»), `NODO` (stato dell'archivio e dei tentativi). Esempio, nodo di destinazione: `CALL IK5PWR`, `SENTITO IK5PWR`, `OGGETTO IU5HJU IK5PWR 5000 rete` → il nodo manda in seriale la richiesta in voce; `TESTO V3 IK5PWR>IK5PWR/N SI` → parte la trasmissione; `ESITO OK` → consegnato, oggetto cancellato. **Mai eseguito su una scheda.**

**Da fare:** le porte vere (testi V2 in voce con la voce del nodo; sessioni dati con la SD come sorgente e destinazione; client del reflector con `REFL_INOLTRO`/`REFL_ESITO` e un messaggio nuovo «consegnato» fra nodi, che oggi nel reflector V3 non c'è; inoltro per radio fra nodi); il testo «da» nella visualizzazione della mobile destinataria; la ripetizione dei mancanti nel CQ (`CqAlly`) dentro la sessione dati.

## 10. Memoria e partizioni: primi numeri dalla T3 (07/12/2026)
Prima prova su una T3 V1.6.1 con SD SDHC da 8 GB (nessuna radio in uso): **avvio senza riavvii**, radio SX1278 inizializzata a R10, `PROVA` 14 controlli su 14 in circa 1,4 s e **nessuna perdita di memoria** (heap identico prima e dopo, due volte). Heap libero: 213 KB all'avvio, 185 KB dopo la SD, 166 KB dopo il Bluetooth, **116 KB con anche il Wi-Fi acceso**; minimo 108 KB durante `PROVA`; blocco massimo 102 KB (un oggetto da 64 KB non si tiene in RAM: va letto e scritto a blocchi dalla SD). Guscio 2944 byte, archivio logico 1416 byte. SD: scrittura 379 kB/s, lettura 423 kB/s a 4 MHz; l'area OTA da 4 MB si crea in circa 10 s, una volta. **Partizioni:** il nodo usa `min_spiffs.csv` (due slot da circa 1,9 MB) perché con `huge_app.csv` l'OTA a doppia partizione non è possibile; il programma è circa 1,1 MB. **Da misurare** con la voce V2 dentro (il suo stack costa RAM). Dopo il cambio di tabella si riscrive tutta la flash: riscrivere `CALL IU5HJU` (il nominativo sta nella memoria interna, non sulla SD) e **la SD non va riformattata**.

## 11. L'OLED del nodo (07/12/2026)
Il nodo ha un OLED minimo (SSD1306 128x64, a bordo della T3 V1.6.1) perché il sysop capisca che cosa sta facendo. **Stesso disegno e stessi font della mobile** (`display_model.h`, `display_draw.h`), con la lettera **N** in alto a destra. Schermate (`node_display.h`):
| Situazione | Riga grande | Righe sotto |
|---|---|---|
| a riposo | `ASCOLTO` | ultimo evento per 20 s («Consegnato a IK5PWR», «Inoltro via Internet», «CQ trasmesso»), poi «oggetti in attesa» o «archivio vuoto»; «Archivio: N oggetti» |
| dopo il SÌ o in sessione dati | `RICEVO` | `da IU5HJU`, `sessione dati` |
| richiesta in voce alla destinataria | `AVVISO` | `a IK5PWR`, `attendo risposta` |
| trasmissione dalla SD | `INVIO` | `a IK5PWR`, `dalla SD` |
| inoltro | `INOLTRO` | `per IK5PWR`, `via Internet` o `via radio` |
| CQ | `CQ` | `avviso in voce` o `trasmissione unica` |
| radio che non parte / nominativo mancante | `ERRORE` / `SOLO RX` | `radio` / `Imposta il nominativo` |
In alto nominativo e frequenza («IU5HJU/N 433.475MHz»); in basso a sinistra i MB liberi dell'archivio (o `NO SD`), a destra `rete su` o `rete giu`.

**Quando NON si disegna** (la regola già trovata sulla mobile: con l'FSK i frame arrivano ogni 4-6 ms e il disegno costa circa 25 ms di I2C; `docs/negoziazione-fsk.md`, `docs/display-v3.md`):
- **durante le fasi critiche**: dopo il SÌ con la radio sui dati, la sessione dati, la trasmissione dalla SD, il CQ e l'inoltro per radio, **si disegna UNA volta sola all'ingresso** (la schermata «RICEVO da …» o «INVIO a …») e poi **niente** fino alla fine, anche se qualcosa cambia; nessun accesso alla SD per aggiornare i MB liberi;
- **a sessione finita** si aspettano **0,6 s di quiete** dall'ultimo frame radio e poi si ridisegna;
- **a riposo** si ridisegna solo se la schermata è cambiata e **non più di due volte al secondo**; nessun aggiornamento periodico a intervalli fissi; i MB liberi si rileggono al massimo ogni 10 s;
- il trasferimento I2C gira in un **task a parte** (3 kB di stack), così il ciclo principale non si ferma;
- `DISPLAY 0` lo **spegne davvero** (schermo cancellato e pannello in `DISPLAYOFF`), `DISPLAY 1` lo riaccende e ridisegna. *Correzione del 07/12/2026: la prima versione smetteva solo di ridisegnare e l'ultima schermata restava accesa (visto sulla T3).* La stessa correzione vale anche per la mobile, che usa lo stesso pilota (`display_oled.h`): non provata.
**Provato sul PC** (`tests/test_node_display.cpp`, 35 controlli: schermate, righe entro 21 caratteri, regola delle fasi critiche); **mai visto su un OLED vero**. `lastRadioMs` (l'istante dell'ultimo frame radio) lo dovrà aggiornare chi riceve i frame: oggi, senza porte radio vere, vale 0 e il nodo risulta sempre «tranquillo».

## 12. Le porte radio del nodo (07/12/2026): che cosa c'è e che cosa no
Il guscio (§9) parla con la radio attraverso `Ports`. Ora le porte radio ci sono, ma **mai provate su una scheda e mai in aria con una radio V2**.
**Come sono fatte** (tutto sul PC contro il codice vero della v2 e il mezzo vero; sorgenti in `firmware/v3/src/`):
- **`node_v2text.h` — testi V2 senza la voce.** La voce completa costa circa 167 kB di heap e il nodo ne ha circa 108: non ci sta. Un testo V2, però, è un solo pacchetto (modo 7, nominativo, testo): basta il formato dei pacchetti della v2 (`packet.cpp`, `position.cpp`, `profile.cpp`, **non modificati**) e i parametri radio della voce Standard (**SF7, banda 250 kHz, CR 4/5, preambolo 12 simboli, sync word 0x4C**, intestazione esplicita, CRC). Si manda due volte a un secondo di distanza; la seconda copia si scarta. 15 controlli contro il codice vero della v2.
- **`node_data.h` — sessioni dati dai file.** Il nodo **non accetta** offerte di dati finché non è in ascolto (dopo il SÌ del dialogo in voce); riceve nel file `/oggetti/<id>.bin` (con destinatario finale e NET), cancella il file se la sessione non finisce; trasmette dal file a una mobile o in CQ, a blocchi (nessuna copia in RAM). Semplificazioni dichiarate: l'oggetto si ritrasmette **a un solo livello** (i livelli di qualità non si conservano sulla SD); il **CQ è un invio a «CQ» del mezzo**, non il gruppo a slot (che nemmeno la mobile ha ancora nel mezzo). 16 controlli con due stazioni e il canale simulato.
- **`node_radio.h` — le porte.** Radio unica con due modi: **VOCE** (ascolta e manda i testi V2, la voce ha sempre la precedenza) e **DATI** (la Station del mezzo). Passa ai dati solo dopo il SÌ (e dopo la seconda copia del testo) o per trasmettere; torna in voce a fine lavoro. Ogni frame V2 con un nominativo vale come «sentito» (rubrica del nodo). 12 controlli: dal testo V2 della mobile alla consegna alla destinataria, con voce occupata, con guscio, mezzo e canale simulato.
- **`radio_board.h`** (in comune con la mobile): `setV2()` e `setV3()` per cambiare modulazione, `serviceV2()` per i frame V2, `channelBusyV2()` (CAD come la v2). In modo V2 `setRung()` ricorda il gradino senza toccare la radio.
- **`main_nodo.cpp`**: i file sulla SD (`SdFs`: il file in scrittura resta aperto durante la sessione), il collegamento radio e il giro del nodo. Nuovi comandi: `LOC <locatore>` (la **posizione del nodo**, per esempio `LOC JN53ab`, va in ogni offerta: regola fissa del progetto; senza, il nodo lo dice all'avvio). Il guscio parte da solo all'avvio se il nominativo c'è e la radio resta in **modo VOCE**; la riga `[misura] dopo il guscio e la radio in voce` dice quanta memoria costa.
**Che cosa NON c'è ancora** (da scrivere): il **client del reflector** (l'inoltro via Internet è ancora simulato dal banco: `RETE`, `ESITO`) e il messaggio «consegnato» fra nodi; l'**inoltro per radio** all'altro nodo; il **CQ a gruppo** con slot; la ripetizione dei mancanti nel CQ (`CqAlly`) dentro la sessione dati; il «da IU5HJU» sulla mobile destinataria.
**Rischi da misurare sulla scheda:** (1) **memoria** con la Station, il guscio e la radio in voce (le righe `[misura]`); (2) **scrittura sulla SD pezzo per pezzo** con i gradini FSK veloci (frame ogni 4-6 ms): se la SD si ferma qualche ms si perde qualche frame (si recupera con le ritrasmissioni, ma rallenta); (3) **i parametri V2**: sono quelli del profilo Standard letti dal codice della v2, ma la prima prova vera è con una radio V2 vicina (un testo trasmesso dal nodo deve comparire sulla V2; un testo V2 deve comparire nel log del nodo); (4) il rilevamento «canale occupato» (CAD) e il cambio di modo in presenza di voce.

## 13. Il nodo in rete: client del reflector e passaggio degli oggetti (07/12/2026)
**Client del reflector** (`firmware/v3/src/refl_client.h`). Usa il collegamento della v2 **senza modificarlo** (`lcr::NodeLink`: HELLO, sfida, risposta, keepalive, firma HMAC-SHA256, contatore) e aggiunge l'estensione V3 in HELLO e KEEPALIVE (dopo i 9 byte di stato: `V3`, revisione, capacità) e i frame REFL_ANNUNCIO, REFL_INOLTRO e REFL_ESITO. **Provato su socket UDP veri contro il reflector V3 di riferimento in Python e contro il reflector C++ della v2 con la patch** (`tests/interop/test_refl_client.py`): i due nodi si collegano, la busta arriva al gateway che ha annunciato la destinazione con il ttl ridotto di uno e il frame intatto, il mittente riceve CONSEGNATO o NON TROVATO.
**Come viaggia un oggetto fra due nodi** (`firmware/v3/src/node_net.h`, protocollo «NOBJ» nostro, dentro la busta INOLTRO: il reflector non va modificato). Il reflector inoltra al gateway che ha **sentito la destinataria** (dal suo annuncio, 10 minuti); NB risponde al nodo di origine perché **ogni nodo mette nell'annuncio anche se stesso**. Frame: START (dimensione, CRC32, tipo, mittente, destinataria, NET), DATA da 200 byte, ACK cumulativo (completo/fallito), DELIVERED fino a 3 volte, con finestra di 4 frame, ripresa dal primo non confermato dopo 3 s e tempo massimo senza progressi di 30 s. NB verifica il CRC prima di confermare, scrive il file sulla SD e passa l'oggetto al guscio come «arrivato dalla rete» (si consegna solo lì). Un ESITO NON TROVATO fa fallire subito l'invio (il guscio ritenta a scalare). **Provato** con due nodi completi (guscio, archivio, client) e il reflector C++ vero su UDP (`tests/interop/test_node_net.py`): oggetto da 20000 byte, richiesta alla destinataria, trasmissione dall'archivio di NB (contenuto identico), avviso «consegnato» a NA e testo «consegnato a IK5PWR» al mittente; archivi vuoti alla fine.
**Sulla scheda** (`main_nodo.cpp`): Wi-Fi con `WIFI <ssid> <password>` (**salvato**: il nodo si ricollega da solo), `REFLETTORE <host> <porta> <idnodo> <chiave di 32 cifre esadecimali>` (stessi id e chiave del file dei client del reflector: una riga `id chiave nominativo` per ogni nodo, come per un nodo v2; poi riavviare). Con il reflector configurato `RETE ON|OFF` non serve più (la rete è vera) e la riga `rete su/giu` dello schermo dice lo stato vero del collegamento. Senza reflector il nodo usa ancora la rete simulata dal banco.
**Limiti da sapere:** il reflector limita ogni client a circa 1200 buste al minuto e 256 kB ogni 10 minuti: un oggetto da 64 kB usa circa 330 buste di dati più le conferme, quindi **3-4 oggetti grandi ogni 10 minuti per nodo**. Il nodo mette fra i «sentiti» le stazioni di cui sente un pacchetto V2 con il nominativo; **i frame dei dati V3 (Station) non alimentano ancora i «sentiti»**. Non c'è ancora l'inoltro per radio fra nodi quando Internet manca. Il nome del reflector si risolve quando il Wi-Fi è su; l'id del reflector è 1000 come nella v2. **Mai eseguito su una scheda e mai con un reflector di produzione.**

## 14. Il ripetitore della voce standard V3 (08/12/2026)
**Stato: provato sul PC (mezzo radio simulato, mobili con la sessione bloccata vera) e compilato dalla CI; MAI in aria.** Il nodo può ripetere la voce standard V3 delle mobili: ritrasmette i pacchetti così come sono con il bit RELAYED. **Non ha Codec2, audio né PTT**: la RAM della voce V2 (circa 168 kB) per il nodo non serve.
- **Voce V3 sempre attiva (09/12/2026):** con il nominativo il nodo ascolta sempre la voce standard, la manda in rete e trasmette i flussi da Internet; la spunta/`RIPETITORE ON` aggiunge solo la ripetizione radio → radio (vedi voce-standard-v3.md §12).
- **Accendere il ripetitore isofrequenza:** `CALL`, `LOC` (il ripetitore trasmette nominativo e posizione, sempre), poi `RIPETITORE ON` e riavvio. `RIPETITORE STATO` mostra pacchetti ripetuti, sentiti, doppi, persi, identificazioni e i conflitti di frequenza.
- **Un ripetitore per turno:** il primo che vince l'elezione (ritardo da 0 a 200 ms secondo la qualità: il segnale migliore parte per primo) ripete tutto il turno; gli altri, sentita la sua copia RELAYED, tacciono. Un RELAYED non si ripete mai.
- **Due nodi che si ascoltano: frequenze diverse.** Il nodo ascolta i frame NODO degli altri; se ne sente uno su un canale che si sovrappone al suo (meno di 250 kHz, negli ultimi 30 minuti) lo segnala e **non ripete** finché il sysop non cambia canale. I nodi in isofrequenza sono solo quelli distanti che non si sentono: lì l'ascolto da solo protegge poco (il voto sul canale di servizio resta l'opzione). `NODOVISTO <nominativo/N> <kHz>` annota un nodo per provare il controllo.
- **Identificazione:** il nominativo /N (come TESTO 14/12) a fine conversazione (30 s senza turni) e ogni 10 minuti di attività, solo a canale libero; la mobile mostra l'ultimo nodo sentito.
- **La voce ha la precedenza:** la radio non passa ai dati con un turno aperto o un pacchetto da ripetere; **con la radio sui dati il nodo è sordo alla voce** (finestre dati brevi non ancora realizzate). I frame NODO 14/8 (frequenza del nodo) si mandano dopo ogni identificazione e si ricevono sul canale di lavoro: il conflitto fra nodi sulla stessa frequenza si segnala da solo (provato sul PC). La seconda copia dei testi aspetta che il ripetitore sia libero.
- **Testi:** con il ripetitore acceso il dialogo con le mobili usa TESTO 14/12 (due copie a 1 s, stesso identificativo); spento, restano i testi V2.
- **Da fare:** ponte via reflector (formato della busta per un turno, deduplica radio/Internet), ricezione dei frame NODO dalla radio, dialogo con il nodo anche sulla mobile, prova in aria (piano V1-V8 in [piano-prove-schede-v3.md](piano-prove-schede-v3.md)).


## Primo avvio: perché il nodo «non riceve» (09/12/2026)
Il guscio, la radio e il ripetitore nascono **solo all'avvio e solo con il nominativo impostato**: un nodo appena caricato, senza `CALL`, **non ascolta niente** (lo dice ora una riga all'avvio). Sequenza: `CALL <nominativo>` (il nodo si riavvia da solo), `LOC <locatore>`, `RIPETITORE ON` (si riavvia da solo), poi `RIPETITORE STATO`. Prima della correzione dopo `CALL` il nodo restava sordo finché non lo si riavviava a mano (trovato nella prima prova su scheda, 09/12/2026).

## Collegare il nodo al reflector per la prova (09/12/2026)
**Sul server (reflector V3, modo voce 4, aggiornato con `reflector/aggiorna-reflector-v3.sh`):** nel file dei client (`--config`, la stessa riga della v2: `id  chiave(32 cifre esadecimali)  nominativo [nome]`) aggiungi il nodo, per esempio `21 <chiave> IU5HJU/N nodoT3` (la chiave: `openssl rand -hex 16`; l'id è un numero diverso dall'id del reflector, di base 1000, e dagli altri client). Riavvia il servizio o ricarica i client dalla pagina di amministrazione. La porta UDP del reflector (di base 5400) deve essere raggiungibile dal Wi-Fi del nodo.
**Sul nodo (una volta sola, tutto salvato):**
1. `WIFI <ssid> <password>` (senza spazi nel nome o nella password): lo dice con IP e RSSI; se «NON collegato» ricontrolla.
2. `REFLETTORE <host> <porta> <id> <chiave>` (stesso id e stessa chiave del file dei client; l'id del reflector è fisso a 1000): il nodo si riavvia da solo.
3. Dopo il riavvio: `REFLETTORE STATO` dice Wi-Fi, collegamento (**ATTIVO** dopo qualche secondo), se il reflector è V3 e i contatori (firme errate = chiave sbagliata; datagrammi mandati ma nessuno ricevuto = porta o firewall).
4. Sul reflector: nel registro compare «client … collegato» e «dichiara il V3»; sulla mappa il nodo (con la sua posizione) è **arancione**.
5. `RIPETITORE STATO` ora mostra anche «mandati in rete» e «trasmessi da Internet» (il ponte della voce); con due nodi collegati allo stesso reflector si prova P2.
Non provato su schede né su un server vero.

**Prova del solo percorso nodo → reflector (senza radio, 09/12/2026):** `VOCETEST [pacchetti]` (di base 8, al massimo 40) manda al reflector un turno di voce finto (silenzio, nominativo e posizione del nodo, un pacchetto ogni 0,48 s); serve il collegamento ATTIVO e il ripetitore acceso. Sul reflector deve comparire «parla (voce V3)» e «fine trasmissione»; un altro nodo V3 collegato lo trasmette in aria, un client v2 lo riceve tradotto. Se qui non succede niente, il problema è fra il nodo e il reflector (versione del reflector, modo voce, rete), non la radio.

**Pagina di configurazione sulla rete di casa (09/12/2026):** con il Wi-Fi collegato il nodo serve `http://<indirizzo>/` (utente `volora`, password di 8 cifre: la riga `[web]` all'avvio o «Mostra» nella pagina USB). Stesse impostazioni della pagina USB, un solo riavvio ([pagina-configurazione-v3.md](pagina-configurazione-v3.md)). Non provata su schede.

## Identificativo a mano (09/12/2026)

Per provare il nodo senza aspettare gli intervalli: il pulsante **«Trasmetti l'identificativo adesso»** nella pagina del nodo (USB: `configura.html`; rete di casa: la pagina del nodo) o il comando `IDENTIFICA`. Il nodo dice il nominativo con il `/N` e subito dopo manda il frame NODO con la frequenza, **solo se il canale è libero**. Serve il locatore (`LOC`). Non cambia impostazioni e non riavvia. Provato sul PC (pagine e `test_voice_repeater.cpp` caso 22), non su schede.

## Wi-Fi che non si collega o cade (11/12/2026)

Il nodo usa la **stessa logica della v2** (`wifi_retry.h`, copiata; v2: `docs/prove.md` e `docs/banco-nodo.md`): un solo `WiFi.begin()` all'avvio e la riconnessione automatica dell'ESP32 non bastano quando la rete manca all'avvio o sparisce e torna (hotspot del telefono). Dopo **20 s** dalla perdita, o dall'avvio se non si è mai collegato, e poi **ogni 20 s**, il nodo richiama `begin()` con le stesse credenziali; **ogni 4 tentativi** spegne e riaccende anche la radio Wi-Fi; non smette mai. Sulla seriale: `[wifi] collegato a …`, `[wifi] PERSO (motivo N)`, `[wifi] ancora giù da N tentativi (ultimo motivo …)`. Provato sul PC (la logica, `tests/test_wifi_retry.cpp`, copiata dalla v2); il collegamento vero no.


**Wi-Fi e Bluetooth insieme (11/12/2026, trovato su scheda):** il nodo ha il Bluetooth acceso, e con Wi-Fi e Bluetooth insieme il modem sleep del Wi-Fi **deve restare attivo**: `WiFi.setSleep(false)` (che la v2, senza Bluetooth, usa) fa `abort()` all'avvio e il nodo si riavvia in ciclo («Should enable WiFi modem sleep when both WiFi and Bluetooth are enabled»). Il nodo usa `setSleep(true)`. Regola: dalla v2 si copia la logica dei ritentativi, non le impostazioni che dipendono dall'assenza del Bluetooth.
