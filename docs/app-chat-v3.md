# App V3: modalita' «Chat» (voce, immagini e piccoli file) — STUDIO del 21/12/2026

**Stato:** la nota «nessun codice» e' superata: l'app esiste (`app-chat/`, v24 al 22/12/2026, vedi `docs/stato-sessione.md`). **Dalla v24 i testi corti (fino a 140 byte) partono come messaggi autonomi con ACK** (stati «inviato» e «consegnato») e c'e' la spunta **«compatibile MeshCom»** (ASCII, 150 caratteri) in vista dell'invio futuro sulla rete MeshCom: [messaggi-testo-v3.md](messaggi-testo-v3.md). Testo originale dello studio: **nessun codice**. Mockup di partenza: [mockup-chat-voce-v3.html](mockup-chat-voce-v3.html) (confermato dall'autore il 21/12/2026: «e' quello che intendevo»).

## 1. Idea (dell'autore)
- La pagina/app di oggi (`site/telefono.html`, 1313 righe, la stessa dentro l'app Capacitor) e' **la parte tecnica**: serviva a sviluppare e provare il modo di trasmissione.
- Serve una **modalita' nuova, il piu' vicina possibile al mockup**: chat in stile WhatsApp/Telegram, una chat per destinatario (nominativo, nodo, «CQ · tutti»), **cronologia che resta sul telefono**, messaggi **vocali** (Codec2 1200, massimo 30 s, registrati e codificati sul telefono: `messaggi-v3.md` §6b), **immagini e piccoli file** nelle stesse chat, testi.
- Gli stati sono quelli del protocollo (in invio con avanzamento e gradino, consegnato, non consegnato con «Riprova», ricevuto incompleto). Rapporto di segnale e posizione sempre visibili.

## 2. Cosa c'e' gia' (letto in `site/telefono.html`)
- Sezioni tecniche in fila: collegamento e posizione, impostazioni, **Invia** (immagini, file, testi), **Ricevuti dalla radio** (solo in memoria: anteprima o link «Scarica», **si perde ricaricando la pagina**), mappa, Sysop, registro.
- Memoria sul telefono: solo **localStorage** (tracce, rubrica dei nodi). **Nessuna cronologia** dei messaggi e nessun archivio di oggetti.
- Invio/ricezione di oggetti (OFFER, ripetizioni selettive, via nodo, CQ) e immagine progressiva (`site/jpeg_prog.js`): **funzionano e vanno riusati**, non riscritti.

## 3. Cosa manca per la chat (da decidere, una cosa alla volta)
1. **Dove sta la modalita' Chat:** schermata principale dell'app, con la pagina tecnica che diventa una sezione «Scheda/Esperto»? Stessa pagina o pagina nuova?
2. **Memoria dei messaggi:** una base dati nel telefono (IndexedDB: blob e indice per chat; localStorage non basta), limiti di spazio, cancellazione, esportazione.
3. **Chat e destinatari:** come si decide a quale chat appartiene un oggetto ricevuto (mittente e destinatario sono nell'OFFER), chat «CQ · tutti», chat via nodo, nomi o soli nominativi.
4. **Ricezione con lo schermo spento / app in sfondo (punto critico):** il WebView si congela a schermo spento (visto con il GPS); una chat che riceve solo con lo schermo acceso e' debole. Servirebbe una parte nativa (servizio in primo piano che tiene il collegamento con la scheda, salva i messaggi e avvisa). **Da studiare prima di tutto il resto.**
5. **Vocali:** Codec2 nell'app e nella pagina (per esempio compilato in WebAssembly dalla libreria delle schede); microfono, livello d'ingresso come sulla scheda (passa-alto 300 Hz, circa -24 dBFS), riproduzione, messaggio incompleto; formato dell'oggetto voce riscritto per il 1200 (6 byte per frame da 40 ms).
6. **Immagini e file nelle bolle:** anteprima, qualita' e dimensione scelte in base al collegamento, limiti sui file.
7. **Cosa resta della pagina tecnica** (impostazioni, Sysop, registro, mappa) e della versione per il browser con Web Bluetooth.

## 3b. Decisioni dell'autore del 21/12/2026
- **La chat e' la schermata principale** della modalita' nuova.
- **App separata:** un APK nuovo (`app-chat/`, `it.iu5hju.volora3chat`, «VoLoRa Chat»), **senza toccare l'app esistente** (`app/`): resta un sistema funzionante di base, e la nuova e' in sviluppo.
- **REGOLA PRINCIPALE: l'app deve funzionare senza Internet ne' Wi-Fi** (scritta in `CLAUDE.md`, con la prova automatica `app-chat/tests/run_offline.js`). Conseguenze per il disegno: codec e librerie dentro l'APK, memoria dei messaggi sul telefono, niente CDN ne' servizi in rete, mappa solo come extra quando c'e' la rete.

## 3c. Memoria dei messaggi: DECISIONI del 21/12/2026 (nessun codice)
- **Tutto resta sul telefono finche' l'utente non lo cancella** (nessuna pulizia automatica) e **si puo' esportare** (e importare) a file: funziona anche senza Internet.
- **Cosa si salva per ogni messaggio:** mittente e destinatario (nominativi), tipo (voce, testo, immagine, file), ora, direzione, stato (in coda, in invio, consegnato, non consegnato, ricevuto incompleto), rapporto di segnale e posizione (gradino, RSSI, SNR, distanza: sempre), contenuto (byte del vocale, immagine, file). Contatore dei non letti e bozza del testo.
- **Spazio:** vocale da 30 s = 4,5 kB; immagini e file piccoli da pochi kB a circa 30-64 kB; circa 11 MB all'anno con 10 messaggi al giorno (calcolo, non misura).
- **Dove:** per cominciare **IndexedDB** nella pagina dell'app (indice per le chat e contenuti a parte); **tutto dietro un piccolo strato** (leggi chat, aggiungi messaggio, cambia stato, leggi contenuto) perche' **se la ricezione in sfondo sara' nativa** (servizio dell'app che tiene il Bluetooth a schermo spento: punto 4 del §3) **il database dovra' diventare nativo** e le schermate non devono cambiare. La firma stabile fa si' che gli aggiornamenti non cancellino i dati; si perdono solo disinstallando l'app o cancellando i suoi dati.
- **Regole:** il messaggio nasce **«in coda» prima dell'invio** e cambia stato man mano; se l'app si chiude a meta' diventa «interrotto, Riprova»; nessun doppione (mittente + identificativo dell'oggetto); cancellare un messaggio, una chat o tutto, con conferma; contatore «memoria: N messaggi, X MB».
- **Limite accettato:** a telefono non collegato la scheda non accetta oggetti, quindi non c'e' una casella nella scheda: l'app salva solo cio' che ha ricevuto.

## 3d. Ricezione a schermo spento: DECISIONE del 21/12/2026 (nessun codice)
- **Il Bluetooth con la scheda lo gestisce SOLO la parte nativa** dell'app (servizio in primo piano); la pagina non si collega piu' alla scheda: parla con il servizio. Un solo proprietario del collegamento.
- **Perche':** il WebView si congela a schermo spento (visto con il GPS) e non puo' ricevere ne' rispondere ai pezzi richiesti; il collegamento nativo nel servizio ha invece funzionato a pagina ferma (invio nativo della posizione: 100 scritture su 102, fino a 35 minuti, 19/12/2026).
- **Ricezione (radio -> telefono, `docs/ble-telefono.md` §6):** il servizio riceve `E_RX`, i pezzi da `data_out`, controlla il CRC32, manda `C_RX_ACK`, **salva** il messaggio e **avvisa** (notifica e suono); si ricollega da solo se il collegamento cade. La scheda tiene l'oggetto finche' non arriva la conferma: tempi e ripetizioni da guardare con i log.
- **A tappe:** (1) il servizio possiede il Bluetooth, **riceve**, salva e avvisa; l'invio resta nella pagina, a schermo acceso; (2) piu' avanti anche l'**invio** diventa nativo (un messaggio in coda parte anche con il telefono in tasca). L'archivio dei messaggi (§3c) diventa quindi **nativo** quando serve, dietro lo stesso strato.
- **Rischi dichiarati:** il protocollo di ricezione va riscritto in Java (oggi e' JavaScript; si prova in CI contro i vettori del protocollo, il Bluetooth vero solo sul telefono con i log); alcuni telefoni uccidono i servizi per risparmiare batteria (puo' servire l'esclusione dal risparmio energetico); Android vuole una notifica fissa mentre il servizio lavora. Tutto funziona senza Internet.

## 3e. A quale chat appartiene un messaggio: DECISIONI del 21/12/2026 (nessun codice)
- **CQ in una chat sola:** tutti i messaggi a tutti finiscono in **«CQ · tutti»**, con il nominativo di chi parla dentro la bolla; i messaggi **diretti** nella chat del **mittente** (nominativo). Per un messaggio inviato, la chat e' quella del destinatario (o «CQ · tutti»).
- **Proposte non ancora confermate:** chat del nodo per i suoi messaggi (avvisi, risposte); «via nodo» solo come etichetta sulla bolla; chat per nominativo esatto (`IU5HJU/P` diversa da `IU5HJU`, unione piu' avanti); doppioni riconosciuti da **mittente + CRC32 + dimensione** (mai dal solo numero locale); il nominativo si vede sempre; i testi brevi senza destinatario (testi predeterminati) nella chat «CQ · tutti».
- **Cosa sa oggi il telefono** (`E_RX`, `live_bridge.h`): numero locale dell'oggetto, tipo, dimensione, CRC32, mittente; la posizione arriva con `E_PEER`; i testi con `E_TEXT_RX` (RSSI, SNR, mittente, posizione). **Non sa:** a chi era destinato (me o CQ), gradino e livello di ricezione degli oggetti, nome del file, dimensioni dell'immagine, e **quando e' stato spedito** (l'oggetto non porta un'ora: un messaggio consegnato in ritardo da un nodo mostra l'ora di arrivo).
- **Da fare nel firmware (da decidere):** aggiungere in coda a `E_RX` (compatibile con le app vecchie) il destinatario o un segnale «CQ», il livello e il gradino di ricezione, nome del file e dimensioni dell'immagine; valutare un'ora di invio nell'oggetto.

## 3f. Vocali con Codec2 nell'app: DECISIONI del 21/12/2026 (nessun codice)
- **Codec2 gira nella pagina** (WebAssembly compilato in CI dalla stessa libreria delle schede, `esp32_codec2` 1.0.7, il `.wasm` sta nell'APK: nessuna rete); il servizio nativo tiene solo i byte codificati (30 s = 4 500 byte). **Prova prevista sul PC:** gli stessi campioni codificati dal WebAssembly e da `codec_compare` devono dare **byte identici**.
- **Registrazione:** microfono del telefono (permesso RECORD_AUDIO) -> 8 kHz, passa-alto 300 Hz, livello del parlato circa -24 dBFS come sulla scheda (`codec_compare.c`), frame da 40 ms (320 campioni) -> Codec2 1200, 6 byte per frame; **solo 1200, massimo 30 s**. Ascolto: decodifica e riproduzione con il browser. **Prima di inviare qualunque cosa: ascolto a confronto con la voce dell'autore** (originale e dopo il Codec2).
- **PARTENZA SENZA TOCCARE IL FIRMWARE (decisione dell'autore):** il vocale si spedisce come **file** (tipo 1 del `C_BEGIN`) con un'**intestazione riconoscibile** (sigla, versione, codec, numero di frame); chi riceve lo riconosce e lo mostra come bolla vocale. Il tipo «voce» dedicato (`OBJ_VOICE = 3`) si aggiunge piu' avanti, quando il resto funziona.
- **Punto da ricordare:** la scheda offre l'oggetto al telefono **solo a ricezione completa** (CRC giusto): oggi il vocale **parziale («incompleto: 14 s su 22 s») non arriva**; nel mockup e' un obiettivo, non una funzione. Per averlo servirebbe far consegnare i pezzi man mano (firmware).
- **Da provare sul telefono:** permesso e qualita' del microfono, livello d'ingresso, riproduzione (altoparlante), tempi.

## 3g. Immagini e file nelle bolle: DECISIONI del 21/12/2026 (nessun codice)
- **Dimensione dell'immagine con tre preset che mostrano il TEMPO STIMATO** (invece dei kB): per esempio «Piccola 5 kB, circa 12 s», «Media 10 kB, circa 25 s», «Grande 40 kB, circa 100 s» (esempi a R7; i valori veri si calcolano dal gradino noto). Anteprima prima dell'invio; se il tempo supera i 2 minuti l'app lo dice.
- **Bolla immagine:** miniatura, tocco = schermo intero con zoom e «Salva»; il **JPEG progressivo a tre livelli** si mostra come «livello 1 di 3, sfocata» e poi si affina (a differenza del vocale, l'«incompleto» esiste gia' per le immagini); in invio barra e byte.
- **Bolla file:** icona, nome, dimensione, tipo, «Apri» / «Salva»; **mai aperto da solo**. Il nome non arriva in `E_RX` (solo tipo, dimensione, CRC, mittente): **«busta» dell'app** (sigla, versione, tipo, nome, dati; circa 30-40 byte), la stessa idea del vocale, **senza modificare il firmware**.
- **Limiti attuali** (`ble-telefono.md`): testo fino a 1 kB, oggetto fino a 64 kB, **un oggetto alla volta** (il secondo trova la scheda occupata): i messaggi aspettano «in coda» e partono uno alla volta; la coda e' salvata.
- **Da decidere dopo:** come salvare e aprire un file su Android senza Internet (probabile piccola parte nativa per «Salva» e «Apri con...»).

## 4. Ordine proposto (da approvare, niente e' iniziato)
Prima le decisioni 1-4 qui sopra (struttura, memoria, chat, ricezione in sfondo), poi il disegno definitivo delle schermate, poi lo sviluppo a piccoli passi con prove sul PC e sul telefono, **dichiarando sempre cosa e' provato su schede e cosa no**.

## Immagini con la scheda in Voce standard: passaggio ai Dati (DECISO e scritto il 23/12/2026, app v28; provato SOLO sul PC con la scheda finta)
La scheda sta quasi sempre in **Voce standard**; le immagini si mandano solo in **Dati** (la RAM della voce non basta: in Voce restano circa 70 kB). Il cambio di modo da e verso i Dati **riavvia la scheda** (circa 10-15 s: dai log del 23/12/2026 il Bluetooth si ricollega ~9 s dopo il riavvio).
**Decisioni dell'autore:**
1. **Conferma la prima volta, poi si ricorda** (menu: «Immagini: passa ai Dati senza chiedere» / «chiedi prima»).
2. **Ritorno in Voce standard solo a comando:** barra gialla «Scheda in modo Dati: la voce e' spenta · Torna in Voce standard» (elenco e chat) e una domanda a invio finito («Resto in Dati» / «Torna in Voce standard»). Niente ritorno da solo.
3. **Messaggi in attesa di conferma:** l'app lo chiede («Aspetto la conferma (fino a 60 s) o passo lo stesso?»).
**Come funziona:** l'immagine in coda con la scheda non in Dati → domanda → `C_CMD «MODO DATI»` → il messaggio mostra «Passo ai Dati» → ricollegamento automatico e `E_RADIO` modo 3 (Dati) → l'app manda da sola l'immagine (al massimo 90 s; dopo si prova comunque, per i firmware senza voce che non dicono il modo). Il ritorno manda `C_CMD «MODO VSTD»`. I messaggi di testo restano senza conferma dopo il riavvio: l'app li segna «la scheda si e' riavviata prima della conferma» (la coda della scheda riparte da zero).
**Non fatto / da provare con le schede:** tutto (mai provato su schede); l'alternativa di mandare immagini restando in Voce (da misurare: RAM e arbitraggio radio) non e' stata sviluppata. Il passaggio automatico della scheda in Dati quando accetta una richiesta di immagine (firmware, gia' presente) usa la stessa barra per il ritorno.
