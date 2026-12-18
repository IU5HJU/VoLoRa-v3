# App Android: la posizione GPS non arriva alla scheda a schermo spento (STUDIO, 17/12/2026)

**Stato:** problema segnalato dall'autore (IU5HJU): con lo schermo spento il Bluetooth «si addormenta» e la scheda mobile non riceve più la posizione GPS aggiornata. L'app è autorizzata a lavorare in background e mostra la notifica fissa. **Nessuna correzione scritta; la causa NON è ancora individuata.** Il servizio in primo piano è nel codice come «MAI provato su un telefono» (`PosizioneService.java`). Qui c'è la catena, che cosa manca nel codice e come si trova la causa.

## 1. La catena (letta nel codice)
1. `PosizioneService` (servizio in primo piano, tipo `location`) legge il GPS con `LocationManager` ogni 3 s.
2. Ogni fix va alla pagina con l'evento «posizione» del plugin `GpsTime` (`GpsTimePlugin.fix`).
3. La pagina (`site/telefono.html`, `onGpsFix`) manda un nuovo POSITION alla scheda se ci si è mossi di almeno 25 m o sono passati 60 s (`POS_MOVE_M`, `POS_EVERY_MS`).
4. L'invio è `writeCmd` → plugin Bluetooth LE (`@capacitor-community/bluetooth-le`) → scheda. Se `S.connected` è falso, `sendPos` non fa niente.
Ogni anello può fermarsi. **I punti in cui si può fermare sono quattro: il GPS del servizio, l'arrivo dell'evento alla pagina, la pagina che gira, il Bluetooth.**

## 2. Che cosa manca nel codice (fatti, non ipotesi)
- **Nessun `WAKE_LOCK`** (`scripts/patch-android.py`, `android-src/`): il servizio in primo piano tiene vivo il processo, ma non tiene sveglia la CPU. A schermo spento la CPU può addormentarsi fra un fix e l'altro.
- **Nessuna richiesta di esclusione dall'ottimizzazione della batteria** (`REQUEST_IGNORE_BATTERY_OPTIMIZATIONS`). «Autorizzata a lavorare in background» e la notifica non bastano su molti telefoni: i produttori aggiungono proprie regole (avvio automatico, «attività in background», batteria «nessuna restrizione»).
- Il servizio ha solo il tipo `location`. Con il Bluetooth collegato Android 14 prevede anche il tipo `connectedDevice` (permesso `FOREGROUND_SERVICE_CONNECTED_DEVICE`). **Non so se serva**: è da provare.
- La pagina è nascosta a schermo spento: il WebView la considera «nascosta» (è il motivo per cui il GPS è passato al servizio, 15/12/2026) e Chromium può **rallentare i timer** delle pagine nascoste. La catena passa da promesse e plugin, non da timer, ma `writeCmd` ha pause con `setTimeout` (400 ms ×) e la pagina usa `setInterval`.
- La pagina scrive nel log gli eventi, ma **non registra l'ora dell'ultimo fix arrivato dal servizio né l'esito dell'invio** in un posto leggibile dopo: a schermo spento non si vede dove si ferma.

## 3. Ipotesi, in ordine di probabilità (da verificare, nessuna è provata)
1. **Il telefono ferma o rallenta l'app** (batteria/avvio automatico del produttore) o addormenta la CPU senza wake lock: il servizio vive ma i fix o le scritture si fermano.
2. **Il Bluetooth si disconnette** a schermo spento (e la riconnessione automatica non parte con la pagina nascosta): `S.connected` falso, nessun invio.
3. **Timer della pagina rallentati**: la pausa del `writeCmd` o i controlli di età (`controllaEta`, 5 s) arrivano in ritardo; meno probabile come causa dello stop totale.

## 4. Come si trova la causa (prima di correggere) — DIARIO SCRITTO il 17/12/2026
**Fatto sul PC, non provato su un telefono.** La pagina ha il riquadro «Diario della posizione» (sotto «Usa il locatore»): riga di riepilogo, tasto «Copia il diario», diario con l'ora di ogni passo, che resta anche se la pagina si ricarica (300 righe). Registra: primo fix e pause del GPS oltre 10 s, ogni invio alla scheda (ok, errore o saltato perché la scheda non è collegata), collegamento e caduta del Bluetooth, pagina nascosta/visibile, avvio e stop del GPS e un **battito ogni 30 s** (se gli intervalli reali sono molto più lunghi, scrive «TIMER RALLENTATO»; nell'app aggiunge lo stato del servizio nativo: vivo o fermo, fix nativi, ultimo fix). Parte nativa: `PosizioneService` conta i fix, `GpsTimePlugin.diagnosi()` li dà alla pagina (compilata dalla CI, mai provata su un telefono).

**Come si prova:** collega la scheda, lascia girare il GPS, spegni lo schermo 5-10 minuti (meglio in movimento), riaccendi e apri il diario: «Copia il diario» e incollalo qui. Come si legge: fix che si fermano = GPS o servizio; fix che arrivano ma «invio NON riuscito» o scheda «NON collegata» = Bluetooth; battiti rari = pagina rallentata; nessun battito per minuti = processo fermato.
Aggiungere alla pagina un **diario della posizione che si legge dopo**, con l'ora di ogni passo:
- ora dell'**ultimo fix ricevuto dal servizio** (se si ferma = problema del GPS o del servizio);
- ora e **esito dell'ultimo invio alla scheda** (se i fix arrivano e l'invio no = Bluetooth o pagina);
- ora delle **disconnessioni e riconnessioni** Bluetooth;
- stato dello schermo (visibile/nascosto).
Poi una prova a schermo spento di 5-10 minuti, in movimento, e si legge il diario riaccendendo lo schermo. In più, **sul lato scheda** il log della mobile dice quando arriva un POSITION (se è già stampato; da verificare).

## 5. Correzioni probabili (da decidere con l'autore dopo la diagnosi)
- Wake lock parziale nel servizio mentre la scheda è collegata.
- Richiesta dell'esclusione dalla batteria, con istruzioni sul telefono dell'autore.
- Tipo `connectedDevice` del servizio.
- Se la pagina resta il punto debole: **mandare la posizione alla scheda dal lato nativo** (il servizio scrive direttamente sul collegamento), senza passare dal WebView. È la soluzione più robusta ma la più grande.

## 6. Diario letto il 18/12/2026 (prima prova a schermo spento, su telefono vero)
**Cosa mostra il diario dell'autore (due episodi uguali):**
- Con lo schermo spento la pagina continua a mandare la posizione alla scheda per circa **un minuto**, poi **tutto si ferma per circa 190-220 s**, fino alla riaccensione dello schermo.
- Alla riaccensione: «fix dal GPS dopo 192 s di silenzio», battito «passati 204 s (attesi 30) - **TIMER RALLENTATO**» e subito dopo una **raffica di una settantina di invii** (i fix accumulati).
- Il contatore dei **fix nativi** del servizio sale in ogni caso (198 → 266): **il GPS nativo non si ferma**. Si ferma la **pagina** (il WebView): niente timer, niente invii.
- Nel secondo episodio, alla riaccensione, il Bluetooth era caduto: «invio posizione NON riuscito: Not connected to device», poi «collegamento CADUTO» e ricollegato dopo 2 s.
**Conclusione (dal diario, non da ipotesi):** il servizio e il GPS funzionano; il punto debole è che **l'invio alla scheda passa dal WebView**, che a schermo spento viene congelato. Quindi i punti di §3 «GPS del servizio» e «arrivo dell'evento» sono esclusi; restano **la pagina che gira** (causa) e, in un caso, **il Bluetooth** caduto durante il congelamento.
**Correzione che regge ai dati:** inviare la posizione alla scheda **dal lato nativo** (§5, ultimo punto). Un wake lock o l'esclusione dalla batteria possono ritardare il congelamento ma non lo eliminano (il WebView si ferma comunque). **Non fatta: da decidere con l'autore** (è la correzione più grande: il servizio deve avere il suo collegamento Bluetooth).
**Lato scheda (log della mobile del 18/12):** i BEACON di posizione in voce standard escono ogni minuto finché la pagina manda la posizione, poi **mancano** dalle 18:54:58 alle 18:57:51 (il periodo in cui la pagina era ferma): senza posizioni nuove dal telefono la mobile non si vede più «in movimento». Coerente con il diario.

## 7. Correzione: invio nativo della posizione (scritta il 18/12/2026, su richiesta dell'autore)
**Fatto, compilato in CI, MAI provato su un telefono.** Il servizio «posizione attiva» ora manda lui la posizione alla scheda quando la pagina è ferma (`android-src/PosizioneBle.java`).
- **Come:** la pagina, appena la scheda è collegata e il GPS guida la posizione, dice al servizio l'indirizzo Bluetooth della scheda (`posizioneNativa`). Il servizio apre **un secondo collegamento GATT** (della stessa app) verso la stessa scheda e scrive il comando POSITION (0x02 + blocco da 7 byte, calcolato come `packPos` della pagina) sulla caratteristica dei comandi.
- **Chi manda:** se la pagina ha mandato una posizione negli ultimi 8 secondi (`posizioneInviata`) sta ferma il servizio; altrimenti manda il servizio, con le stesse regole della pagina (nuovo punto se ci si è mossi di 25 m o sono passati 60 s). Così nessuno manda due volte.
- **Fix in ritardo:** alla riaccensione la pagina riceve i fix accumulati. Ora scarta quelli emessi più di 15 secondi prima (campo `em`, ora del telefono): niente raffica di una settantina di invii, la posizione non torna indietro.
- **Wake lock** parziale mentre il servizio è acceso (permesso `WAKE_LOCK`): la CPU non dorme fra un fix e l'altro.
- **Diario:** il battito ora aggiunge «invio nativo armato/spento: riusciti/inviati, errori, ultimo esito» e il numero di fix vecchi scartati. Nel diario compaiono anche «invio nativo della posizione: armato/disarmato».
**Rischio dichiarato:** non so se Android e questa scheda accettano **due client GATT dello stesso telefono** sulla stessa connessione. Se il secondo collegamento non regge, l'esito lo dice (`nativoEsito`: «servizio della scheda non trovato», «errore GATT n», «scollegato (stato n)»...) e la pagina continua come prima a schermo acceso. **Prova da fare:** collega la scheda, GPS acceso, spegni lo schermo 5-10 minuti in movimento, riaccendi e copia il diario: devono comparire invii nativi riusciti e i BEACON di posizione della mobile non devono più fermarsi.
**Non fatto:** tipo di servizio `connectedDevice`, richiesta di esclusione dall'ottimizzazione della batteria. Se il secondo GATT non basta, la strada più robusta resta portare tutto il collegamento Bluetooth nel servizio.
