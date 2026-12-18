# Copertura dei nodi dai segnali di posizione e dalla qualità (STUDIO, 17-18/12/2026)

**Prima prova reale (18/12/2026, 22:31, schermata dell'autore):** mobile IU5HJU in voce standard con locatore fisso → BEACON a R10 → nodo IU5HJU/N (T3, firmware 41b614d) → reflector di Prime con `--coverage-dir` → menu **Coperture** della mappa pubblica: «IU5HJU/N Nodo_V3: R10 4 punti, R5 0 punti, cerchio di partenza 0,1 km, 1 settore su 36 con dati R10». **Funziona tutta la catena per il layer R10.** **Alle 22:35 anche il layer R5** (schermata dell'autore, dopo un PTT dalla mobile attraverso il nodo): «R5 1 punti»; la riga di stato del nodo diceva «ripetitore spento» e il punto R5 è arrivato lo stesso. Non ancora visto: il file scritto sul disco (la prima scrittura oraria è attesa dopo le 23:17), e il comportamento dopo giorni.

**Stato:** studio aperto su richiesta dell'autore (IU5HJU), **riscritto il 18/12/2026** con le regole da lui dettate. **Nessun codice per questa parte, niente provato su schede.** Il disegno si vede nel mockup `docs/mockup-copertura-v3.html` (**dati di esempio inventati**, non misure; allineato il 18/12/2026: menu Coperture, sasso nello stagno, periodo dallo storico).

## 1. L'idea: il sasso nello stagno
Ogni volta che un nodo sente una mobile, conosce **dove** era (la posizione nel frame) e **come** l'ha sentita (RSSI e SNR). Con questi punti la mappa di copertura del nodo **si costruisce da sola e non si butta più**.
- **Primo punto:** si disegna un **cerchio** attorno al nodo. Il **raggio** è la distanza del punto. Esempio: IU5HJU/N sente IU5HJU mobile a 4,5 km → cerchio di raggio 4,5 km (diametro 9 km). È una **previsione**: dice «fin qui si arriva di sicuro», non «più in là no».
- **Altri punti:** la mappa si **adatta**. Dove arrivano punti, il bordo si sposta fino al punto più lontano sentito. Dove non ne arrivano, resta il cerchio.
- **Risultato:** più punti si sommano, più il cerchio **perde la concentricità** e diventa la **copertura reale** del nodo (colline, ostacoli, antenne). La parte teorica si riduce, la parte reale cresce.
- **Un punto non toglie mai** copertura già acquisita. Il bordo si restringe solo per **invecchiamento** (§5).

## 2. I tre layer
| Layer (menu **Coperture**) | Colore | Che cosa mostra |
|---|---|---|
| **Misurata R10** | azzurro | dove il nodo ha sentito la mobile a R10 (BEACON di posizione) |
| **Misurata R5** | arancio | dove il nodo ha sentito la voce a R5 (pacchetto START) |
| **Prevista** | viola | previsione: cerchio di partenza e calcolo dalla differenza di sensibilità (§3) |

- Nome del terzo layer: **«Prevista»** (proposta; «Stimata» è l'alternativa; «simulata» è sconsigliato perché fa pensare a un simulatore). **Da confermare.**
- Sulla barra in alto c'è il tasto **Coperture** con un menu a tendina: ogni layer si accende e si spegne da solo, anche più di uno insieme.
- **Ogni nodo, cliccato**, apre **la sua** copertura (per nominativo del nodo, per esempio IU5HJU/N) con gli stessi layer. Si può anche sovrapporre più nodi.

## 3. La previsione
- **Cerchio di partenza (R10):** raggio = distanza del punto più lontano sentito a R10 in quel settore. È un **minimo** garantito.
- **R5 previsto dal R10 misurato:** sensibilità teoriche **R5 = −121,5 dBm**, **R10 = −137 dBm** (`docs/scala-modi.md`, `docs/hello-r10-nodo-v3.md`): **ΔS = 15,5 dB**. Con un esponente di perdita *n* la portata R5 è quella R10 divisa per **k = 10^(ΔS / (10·n))**:

| n | 2,0 | 2,5 | 2,7 | 3,0 | 3,5 | 4,0 |
|---|---|---|---|---|---|---|
| k | 5,96 | 4,17 | 3,75 | 3,29 | 2,77 | 2,44 |

  Esempio con *n* = 3,0: 4,5 km a R10 → circa 1,4 km a R5. Il contrario (R5 misurato → R10 previsto) si fa moltiplicando.
- **Valore di partenza di *n*: 3,0** (proposta), finché i punti sono pochi. Poi *n* si ricava per nodo dai punti misurati (RSSI contro il logaritmo della distanza). Sulla mappa si scrive **«previsione»** finché i punti sono pochi.
- **Confronto previsto / misurato** (indica dove esplorare):
  - **previsto oltre il misurato** = il modello dice che arriverebbe, ma nessuna mobile c'è stata: **zona da esplorare**;
  - **misurato oltre il previsto** = collegamento migliore del modello (antenna alta, vista libera);
  - **coincidono** = il modello descrive bene il nodo.

## 4. Come si disegna il bordo
- Un punto = nodo + posizione + gradino + RSSI + SNR + ora + nominativo della mobile. Tonalità dal **margine** sul limite del gradino (RSSI meno sensibilità).
- Il bordo si calcola **per settori angolari dal nodo** (proposta: 36 settori da 10°): in ogni settore conta **il punto più lontano**. Settore senza punti = raggio del cerchio di partenza. Fra settori vicini il bordo si raccorda con una linea.
- **Limite noto:** il punto più lontano può coprire un'ombra (valle, edificio) che sta in mezzo. Il bordo mostra «fin dove si è sentiti», non «tutta l'area interna è coperta». Per questo la mappa può mostrare anche i **punti veri** (opzione), un punto per cella.
- Una mobile ferma con tanti punti non pesa più di una in movimento (**un punto per cella**).
- Nessun dato di un nominativo si nasconde: nominativo e posizione sono sempre mostrati (`docs/regole-radioamatoriali.md`).

## 5. Permanenza, invecchiamento e storico
**Le mappe sono permanenti e stanno sul reflector.** Non si ricalcolano da zero a ogni apertura e sopravvivono ai riavvii.

**Due livelli:**
1. **Mappa corrente** (quella che si vede di base): per nodo e per layer, calcolata sui punti degli **ultimi 30 giorni** (proposta). Si salva come file riscritto in modo atomico a ogni aggiornamento (scrittura su file temporaneo e poi rinomina), così un riavvio a metà non la rovina.
2. **Storico** (archivio che non si cancella): **ogni punto ricevuto si aggiunge** a un file del nodo e del mese. I file **crescono**: per questo vanno salvati e deve esserci il modo di recuperarli.

**Invecchiamento:** se per un settore non arrivano punti nuovi per più di 30 giorni, il suo bordo **rientra lentamente** verso il cerchio di partenza (l'antenna può essere spostata, un ostacolo può comparire). Lo storico non cambia: il punto vecchio resta lì.

**Cartella dello storico (richiesta dell'autore, 18/12/2026):**
- Sta sul **disco USB collegato a Prime**, la macchina dove gira il reflector. **Il percorso esatto non è ancora deciso** (non si inventa: da indicare dall'autore).
- Struttura proposta, un file per nodo e per mese:
```
storico-coperture/
  IU5HJU-N/
    2026-12.jsonl      un punto per riga: ora, mobile, lat, lon, gradino, RSSI, SNR
    2026-11.jsonl.gz   i mesi chiusi si comprimono; oltre 6 mesi si cancellano
  <altro nodo>/ ...
  correnti/
    IU5HJU-N.json      la mappa corrente (ultimi 30 giorni)
```
- **Solo aggiunta** nel file del mese in corso; mai riscrittura. I mesi chiusi si comprimono (proposta).
- **Chiunque può cercare una copertura passata:** nella mappa, scelto un nodo, un selettore di **data o periodo** ricostruisce i layer di quel periodo dallo storico, e c'è il **download del file** del mese. Stessa logica dei layer della mappa corrente.
- **Rotazione di 6 mesi con riassunto mensile (decisa dall'autore, 18/12/2026):** i file più vecchi di 6 mesi si cancellano, così il disco non si affolla; prima si salva il riassunto del mese (i 36 raggi, circa 1 kB, per sempre). Studio dello spazio, con i megabyte: `docs/copertura-spazio-v3.md` (stima: da 4 MB per un nodo piccolo a circa 74 MB per un nodo grande, **stime su ipotesi, non misure**).
- **Salvataggio:** nessuna copia su un altro disco (deciso dall'autore, 18/12/2026).

## 6. Da dove vengono i dati
| Strato | Posizione | Qualità | Stato |
|---|---|---|---|
| R10 | BEACON di posizione automatico della mobile (15 byte, `docs/posizione-r10-v3.md`) | RSSI e SNR misurati dal nodo | **la mobile lo manda** (scritto il 17/12/2026, solo modo Dati, mai su schede); **il nodo lo raccoglie (18/12/2026, solo sul PC)**, ma non lo manda ancora al reflector |
| R5 | pacchetto 0 (START) di ogni PTT: porta la posizione (`docs/voce-standard-v3.md`) | rapporto di ricezione del nodo (RSSI, SNR; v2 `quality_report.h`, `kNodeQuality`) | il reflector oggi registra le posizioni (tracce) ma **non** RSSI/SNR per punto |
| Prevista | calcolata | nessuna | da scrivere |

## 7. Che cosa serve per farlo davvero (nessuno è fatto)
1. **Il nodo raccoglie** il BEACON di posizione a R10 con RSSI e SNR. **Scritto il 18/12/2026, provato SOLO sul PC** (`tests/test_node_radio.cpp`, `restPositionBeacon`): `Station::onBeaconPosition` → coda `takePosition` → `NodeRadio::service` → `Shell::onMobilePosition` (coda di 16, `takeMobilePos`), con la riga di diario `[posizione] CALL lat,lon R10 RSSI x dBm SNR y dB` sulla seriale. Il nodo **non lo manda ancora al reflector** e non lo conta fra i «sentiti». **Mai provato su schede: serve il log.** Lezione del 17/12/2026: la prova parte da un `Station` appena creato, senza invii, e il log su scheda si chiede subito.
2. **Il nodo li manda al reflector** con un messaggio nuovo, **REFL_POSIZIONE (83, 21 byte)**: nominativo della mobile, posizione, gradino, RSSI, SNR, secondi dall'ascolto (`refl_client.h`, `pos_uplink.h`). **Scritto il 18/12/2026, provato SOLO sul PC** (`tests/test_pos_uplink.cpp`; il frame è accettato dal reflector vero in `reflector/tests/test_reflector_v3.cpp`). Se il reflector non è collegato i punti restano nella coda del guscio (gli ultimi 16) e partono dopo, con la loro età. **Il percorso intero nodo → reflector su socket non è ancora provato** (`test_node_net.py` non manda posizioni), e mai su schede.
3. **Il reflector registra** nella mappa corrente e nello storico (patch in `reflector/`: la v2 non si tocca). **Scritto il 18/12/2026, provato SOLO sul PC** (`reflector/copertura.patch`, `tools/coverage_store.h`, 44 controlli in `reflector/tests/test_coverage_store.cpp`, avvio e risposte HTTP con curl): archivio su disco in `--coverage-dir` (un file `.jsonl` per nodo e per mese, solo aggiunta), mappa corrente degli **ultimi 30 giorni** in **36 settori**, cerchio di partenza = il primo punto, R5 previsto = R10 / k con *n* = 3,0 (k = 3,286), rotazione di 6 mesi con **riassunto mensile** (cancella solo `AAAA-MM.jsonl` e solo dopo il riassunto). ****Disco meccanico (18/12/2026): scritture raggruppate ogni ora, mappa e elenchi in memoria, rotazione una volta al mese: vedi `docs/copertura-spazio-v3.md` §8.** Senza `--coverage-dir` il servizio è spento: il percorso della cartella sul disco di Prime lo decide l'autore** (non inventato). Non è compresso (niente gzip in questa versione). I punti R10 vengono dai REFL_POSIZIONE; i punti **R5** dai START della voce (posizione di chi parla, **senza RSSI**) del nodo che li ha sentiti; serve la posizione del nodo nella sua presentazione.
4. **Il reflector serve** (fatto, solo PC): `/copertura/nodi.json`, `/copertura/<NODO>/corrente.json`, `/copertura/<NODO>/<AAAA-MM>.json` (dal file del mese o, se cancellato, dal riassunto) e `/copertura/<NODO>/<AAAA-MM>.jsonl` (scarico del file, al massimo 32 MB). Nomi controllati (solo lettere maiuscole, cifre e `-`): niente percorsi fuori dalla cartella.
5. **La mappa** (`reflector/mappa_pubblica.html`): **fatto il 18/12/2026, provato SOLO con un reflector finto** (`tests/page/run_coperture.js`, in CI). Pulsante **Coperture ▾** (compare solo se il reflector ha `--coverage-dir` e almeno un nodo con punti): scelta del nodo (o tutti), i tre layer (Misurata R10, Misurata R5, Prevista con il R5 previsto tratteggiato), il **periodo** (corrente di 30 giorni, i mesi dallo storico, quelli di cui resta solo il riassunto) e il link per scaricare il file del mese. **Il clic su un nodo della mappa apre la sua copertura.** La scelta si ricorda nel browser. Non provata con dati veri.

## 8. Limiti dichiarati
- **Il nodo non sente la mobile in qualunque momento:** a riposo ascolta R10, in voce ascolta R5. La copertura a R5 si riempie solo con le conversazioni vere.
- **Un punto non sentito non si vede:** la mappa mostra dove si è sentiti, non dove non si è sentiti.
- **La previsione vale quanto *n*:** con pochi punti è una stima, e va scritto sulla mappa.
- **La potenza della mobile** deve essere nota o uguale (+17 dBm di base; il +20 del beacon cambierebbe il margine: il frame non la porta).
- Tutto è non provato su schede.

## 9. Decisioni
**Prese dall'autore (18/12/2026):**
- Mappe **permanenti** sul reflector, che si adattano ai punti in arrivo; cerchio di partenza che diventa copertura reale.
- Layer dal tasto **Coperture**: R10, R5 e una terza (previsione).
- **Storico** in una cartella sul disco USB di Prime, consultabile da chiunque; la copertura di ogni nodo si apre cliccando il nodo.

**Decisi dall'autore il 18/12/2026:** rotazione di 6 mesi con riassunto mensile, nessuna copia di sicurezza su altro disco.

**Proposte, da confermare:**
1. Nome del terzo layer: **«Prevista»**.
2. Finestra della mappa corrente: **30 giorni**, con rientro lento dei settori senza punti nuovi.
3. Valore di partenza di *n*: **3,0**.
4. **36 settori** da 10° per il bordo.
5. File dello storico: un `.jsonl` per nodo e per mese, mesi chiusi compressi (rotazione di 6 mesi: **deciso**).
6. **Percorso** della cartella sul disco di Prime: da indicare (copia di sicurezza: no, deciso).
7. Potenza della mobile: si dà per nota a +17 dBm (nel frame, 1 byte, solo se il +20 dBm diventa un uso normale).
8. Dove si vede oltre alla mappa pubblica del reflector: pagina del nodo e app (dopo).

**Chiusa:** il nodo **non** manda un BEACON «sono a R10»: basta il BEACON con l'ora che manda a R10 (nodo a riposo, `docs/posizione-r10-v3.md` §9; provato sul PC, non su schede).

## 10. Da migliorare (annotato il 18/12/2026, non fatto)
- **Mobile ferma:** con il locatore fisso la mobile manda lo stesso punto ogni 10 minuti e ogni volta, dopo 60 secondi, entra nello storico (144 righe al giorno uguali, il contatore «punti» sale senza dire niente di nuovo). Proposta: stesso punto (meno di 10 m) della stessa mobile e dello stesso gradino **al massimo una riga all'ora**. Meno scritture sul disco, meno spazio, la copertura non cambia. Da fare insieme al prossimo aggiornamento del reflector.

## 11. Mappa pubblica: pannello compatto e tutto schermo (18/12/2026, su richiesta dell'autore)
- Il pannello Coperture è una **striscia bassa** (sul telefono parte a destra del pulsante del tutto schermo, e non supera un terzo della mappa); sul PC lascia liberi i **tasti dello zoom**. Etichette corte (R10, R5, Prevista). **Chiudere il pannello non toglie le coperture dalla mappa**: si tolgono con «Togli dalla mappa». Singolare/plurale corretti («1 settore», «1 punto»).
- **Pulsante «Mappa a tutto schermo»** in alto a sinistra della mappa, sul PC e sul telefono: usa la Fullscreen API dove c'è e **sempre** la pagina ridotta alla sola mappa (funziona anche dove la API manca, come su iPhone); restano i pulsanti Coperture e Legenda; Esc o il pulsante di nuovo per uscire. Provato con la pagina in un browser vero e un reflector finto (`tests/page/run_coperture.js`); la Fullscreen API vera non è provata in CI.
- La **legenda** non copre più il pulsante del tutto schermo.

## 12. Posizione del nodo: coordinate decimali oltre al locatore (18/12/2026, su richiesta dell'autore)
- **Il problema:** la pagina del nodo (rete di casa e USB) e il comando `LOC` accettavano solo il locatore di 6 caratteri. Il reflector usa la posizione del nodo come **centro** delle coperture: con il locatore è il centro di un quadrato di circa 7 x 4,6 km, quindi distanze, direzioni e cerchio di partenza erano sbagliati di 2-4 km.
- **La correzione (scritta, provata sul PC, mai su una scheda):** il campo posizione accetta **il locatore OPPURE latitudine e longitudine in gradi decimali** (`43.7693, 11.2559`; anche `43.7693 11.2559`, `43,7693 11,2559`, `43.7693;11.2559`; negativi per sud e ovest). Stesso formato nel comando seriale `LOC 43.7693 11.2559`, nella pagina di rete del nodo e nella pagina USB (`site/configura.html`). Il nodo salva `43.76930,11.25590` (5 decimali) e usa il blocco GPS a 24 bit (precisione circa 1 m) in tutto: reflector, pacchetti, identificativo.
- Codice: `firmware/v3/src/position_text.h`, `nodo_web.h`, `main_nodo.cpp`; prove: `test_position_text.cpp` (23), `test_nodo_web.cpp`, `run_nodo_rete.js`, `run_scheda_nodo.js`.
- **Dopo aver cambiato la posizione:** le coperture già raccolte restano calcolate dal centro vecchio; solo i punti nuovi usano la posizione precisa. Lo storico si può svuotare a mano se serve (da decidere).
