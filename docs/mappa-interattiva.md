# Mappa interattiva VoLoRa: studio (bozza)

> **Stato (07/12/2026): studio con prototipo della fase 1** (§8): pagina `site/mappa.html` con **dati simulati**, provata sul PC. Il resto è studio, senza codice né prove. Quello che segue si basa sulla lettura di `VoLoRa` (v2) e `VoLoRa-v3`; dove una cosa **non è documentata** è scritto "da verificare".
> Regole di progetto rispettate: nominativo, rapporto e posizione sono elementi fissi e sempre trasmessi ([regole-radioamatoriali.md](regole-radioamatoriali.md)); l'infrastruttura v2 **non si modifica** ([compatibilita-v2.md](compatibilita-v2.md)); Internet è solo un aiuto, non il mezzo affidabile ([architettura.md](architettura.md)); in rete viaggia solo lo Standard ([standard-rete.md](https://github.com/IU5HJU/VoLoRa/blob/main/docs/standard-rete.md)).

## 1. Idea

Una mappa **OpenStreetMap** con le stazioni (mobili, nodi, ripetitori, reflector):

- ogni stazione è un oggetto sulla mappa; **quando trasmette cambia colore**;
- compare la **tratta in linea retta** mittente → destinatario; se la comunicazione passa da un nodo, la tratta **passa dal nodo**;
- se la tratta **usa Internet** (nodo ↔ reflector) è **segnalata**;
- **due versioni**: PC e dispositivi mobili;
- **nodi e reflector aiutano a generare le tratte**;
- **offline**: se nodi e mobili sono offline si carica sul telefono la mappa della zona e **ogni telefono ricostruisce la mappa** con i dati GPS e i tag dei nodi.

La linea retta è una **rappresentazione logica** (chi ha sentito chi), non il percorso radio: va detto in legenda.

## 2. Che cosa il progetto già fornisce (la mappa non parte da zero)

| Dato | Dove nasce | Stato |
|---|---|---|
| Nominativo e **posizione del mobile** (GPS o QTH, 7 byte: 24 bit lat + 24 bit lon, passo ~1,2 / 2,4 m) | pacchetto `START` della voce v2, flag `POSITION` | documentato ([protocollo.md](https://github.com/IU5HJU/VoLoRa/blob/main/docs/protocollo.md)); sulla scheda va acceso `pos` |
| Pacchetto **ritrasmesso da un ripetitore** | flag `RELAYED` (bit 7) della v2 | documentato |
| Chi trasmette, **da quale nodo entra in rete** (RX), **a quali nodi viene mandata** (TX), distanza dal nodo, qualità (RSSI/SNR, perdite radio e rete) | **reflector**: pagina pubblica ogni 3 s e `/status.json` | provato su server vero ([reflector.md](https://github.com/IU5HJU/VoLoRa/blob/main/docs/reflector.md)) |
| **Posizione fissa del nodo** (`QTH`, `NODESSID`), ridichiarata ogni 10 min e ricordata in `nodi.cache` | presentazione nodo → reflector (la stessa usata per APRS) | documentato |
| Nodi già visibili su **APRS** (aprs.fi) | invio del reflector ad APRS-IS | documentato; è una mappa di **posizioni**, non di traffico |
| V3: **destinatario** (invio indirizzato, CQ di gruppo, via nodo), **salti** (bit 5-7 del flag), identificativo globale dell'oggetto, **posizione** in POLL-REPLY / OFFERTA / TESTO, **GRAFO di ascolto** con RSSI e SNR | protocollo V3 ([mesh-v3.md](mesh-v3.md), [protocollo-immagini.md](protocollo-immagini.md)) | provato **sul PC**, non su schede |
| Telefono ↔ scheda via **BLE**, `C_POSITION`, app Android Capacitor che incapsula `site/telefono.html` | [ble-telefono.md](ble-telefono.md), [app-android.md](app-android.md) | app compilata dalla CI, **mai provata su un telefono** |

Conseguenza: la **voce v2 è broadcast senza destinatario** (nessun indirizzamento). Per la voce la tratta è quindi *mobile → nodo/ripetitore RX → (Internet) → reflector → nodi TX*, cioè un albero, non una linea mittente → destinatario. Il destinatario "vero" esiste solo per i trasferimenti V3.

## 3. Modello dei dati

```text
Stazione   id (nominativo[+nome nodo]), tipo (mobile|nodo|ripetitore RX/TX|reflector),
           posizione + origine (GPS | QTH | locatore), ultimo ascolto
Evento     t_inizio, t_fine, mittente, modo (voce|testo|V3 oggetto), destinatario|gruppo|broadcast,
           percorso[]  = lista ordinata di tratti
Tratto     da, a, mezzo (radio | internet), qualità (RSSI, SNR, perdite) se nota
```

**Internet** = il tratto nodo ↔ reflector (collegamento UDP VoLoRa-IP). Una tratta "interessa Internet" se contiene almeno un tratto `internet`. Il reflector lo sa con certezza; ogni tratto radio no (lo conosce solo chi ha ascoltato).

## 4. Come si costruiscono le tratte

**Lato Internet (collettore = reflector).** Il reflector conosce già mittente, nodo di ingresso e nodi di uscita. Un evento voce diventa:
`mobile —radio→ nodo RX —internet→ reflector —internet→ nodi TX —radio→ (ascoltatori)`.
Il tratto radio del mobile verso il nodo c'è sempre; i tratti dei nodi TX verso chi ascolta **non sono noti** (nessuna conferma): si disegna solo fino al nodo TX e si colora il nodo come "sta trasmettendo" (il reflector stesso avverte che non può sapere se la scheda trasmetta davvero).

**Lato radio.** Ogni nodo/ripetitore sa chi ha sentito e con che segnale. Fonti utilizzabili senza toccare la v2:
- `START` con posizione → dove si trova il mobile;
- flag `RELAYED` → il tratto è passato da un ripetitore;
- V3: salti nel flag, GRAFO di ascolto, OFFERTA/POLL-REPLY con posizione e margini → tratti radio con qualità.

**Impatto sull'infrastruttura v2:** la strada più pulita è **solo leggere** (estendere `/status.json` del reflector con la posizione del mittente e il percorso). Un reflector V3 compatibile esiste come riferimento Python e patch C++ ([reflector-v3.md](reflector-v3.md), `reflector/`): è il posto naturale per il collettore. Non servono modifiche ai nodi v2 né al formato dei pacchetti.

**Nota sulla posizione.** Oggi la pagina pubblica del reflector mostra solo la *distanza* dal nodo, non la posizione ([reflector.md](https://github.com/IU5HJU/VoLoRa/blob/main/docs/reflector.md), "Riservatezza"). La mappa ha bisogno della posizione; poiché per regola di progetto è sempre dichiarata e trasmessa in chiaro, il collettore la usa così com'è. **Da decidere**: se esporla nello stesso `/status.json` pubblico o in un endpoint della mappa.

## 5. Architettura proposta

```text
 mobile ──LoRa──► nodo/ripetitore RX ──UDP──► REFLECTOR ──UDP──► nodi TX
   │                    │                        │
   │ BLE                │                  collettore mappa
   ▼                    ▼                  (eventi + posizioni)
 App telefono      (V3: grafo,                  │  JSON + SSE
 modalità offline   salti, posizioni)           ▼
                                        Mappa PC   Mappa mobile
```

- **Frontend**: pagina statica con **Leaflet** + tile OSM, come le altre pagine del `site/` (nessun server dedicato, nessuna libreria pesante). Un nucleo JavaScript condiviso, due layout.
- **Tempo reale**: oggi la pagina del reflector fa polling ogni 3 s di `/status.json`; per la mappa basta questo all'inizio; **Server-Sent Events** come passo successivo.
- **Mobile**: stessa pagina dentro l'**app Capacitor** già prevista ([app-android.md](app-android.md)), così il telefono ha anche il BLE e il GPS.
- Il reflector è l'unico punto con la vista completa lato Internet; **senza Internet** non c'è collettore (vedi §7).

## 6. Le due versioni

| | PC | Mobile |
|---|---|---|
| Layout | mappa grande + pannello laterale (stazioni, registro eventi) | mappa a tutto schermo + scheda in basso |
| Informazioni | qualità per tratto (RSSI/SNR, perdite radio e rete), filtri, storico | chi trasmette, tratta corrente, legenda |
| Interazione | passaggio del mouse | tocco, caratteri grandi (come la pagina pubblica del reflector) |
| Risorse | animazioni complete | poche animazioni, aggiornamenti ridotti, schermo che resta acceso |
| Funzioni proprie | più eventi insieme, esportazione | GPS proprio, BLE con la scheda, **offline** |

Grafica (da provare con gli operatori): stazione a riposo = colore per tipo; in trasmissione = colore acceso + alone per la durata; tratto radio = linea continua; **tratto Internet = tratteggiato, altro colore, icona**; il colore non è l'unico segnale.

## 7. Modalità offline

Scenario: nodi e mobili senza Internet (la regola del progetto: "Internet non è affidabile", niente di essenziale deve dipendere da Internet).

1. **Prima**: l'app scarica un **pacchetto zona** = tile della mappa + **rubrica dei nodi della zona** (nominativo, nome, posizione, eventuale tag di zona).
2. **Durante**: il telefono usa il **GPS proprio** e ciò che la scheda gli passa dal BLE. Posiziona le stazioni di cui conosce la posizione e traccia le tratte dai frame **ascoltati** (salti, `RELAYED`, destinatario).
3. La mappa offline è la **vista locale**: mostra solo chi il telefono (e la sua scheda) sente. Va scritto in interfaccia ("ultimo ascolto hh:mm"). Senza reflector non c'è la vista globale.

**Posizione dei nodi senza spendere radio.** Il BEACON V3 è **solo nominativo, 7 byte**; la posizione dei vicini si conosce solo dopo il livello 2 ([mesh-v3.md](mesh-v3.md), §3). Tre strade, non esclusive:
- (a) **rubrica nel pacchetto zona** (costo radio zero): il "tag del nodo" è l'entrata della rubrica; è la strada consigliata;
- (b) posizione appresa durante lo scambio V3 (POLL-REPLY, OFFERTA, TESTO) — già prevista;
- (c) beacon dei nodi con posizione (14 byte invece di 7): costo ~+14 % di tempo in aria, perché il preambolo domina; da valutare solo per i nodi, con intervallo lungo.
Nel progetto c'è già un bit di capacità "annuncio della rubrica" nell'estensione V3 del reflector ([reflector-v3.md](reflector-v3.md), §4): da verificare se è il veicolo giusto per distribuire i tag.

**Da verificare**: **quali frame ricevuti la scheda mobile inoltra al telefono** via BLE (oggi sono documentati comandi per invio/immagini/testo, non un flusso di "tutto ciò che ho ascoltato" con RSSI e posizione dell'altro). Senza questo il telefono vede solo i propri trasferimenti.

**Tile.** I server `tile.openstreetmap.org` non ammettono il download massivo (Tile Usage Policy): il pacchetto zona va prodotto da un estratto OSM (es. Geofabrik) con una pipeline propria (MBTiles/PMTiles) e distribuito dal sito del progetto. Attribuzione «© OpenStreetMap contributors» sempre visibile. Raster con Leaflet all'inizio; vettoriale (MapLibre + PMTiles) solo se la dimensione lo impone. **Dimensioni da misurare** su una zona vera.

## 8. Piano a fasi

| Fase | Contenuto | Esito |
|---|---|---|
| 0 | chiudere le domande del §9 | specifica |
| 1 | pagina Leaflet con **dati simulati** (sul modello dei simulatori già nel repository) e stazioni da `status.json` di un reflector di prova | demo PC, nulla di nuovo da provare su schede |
| 2 | collettore sul reflector (V3 compatibile): posizione mittente, RX/TX, Internet; tratte lato rete | mappa reale della rete |
| 3 | versione mobile dentro l'app Capacitor, GPS del telefono | uso in campo |
| 4 | **offline**: pacchetto zona + rubrica, ricostruzione locale, flusso dei frame ascoltati dalla scheda | mappa senza Internet |
| 5 | tratte radio V3 (salti, grafo di ascolto, qualità per tratto) | mappa completa |

### Fase 1: prototipo (07/12/2026), provato sul PC, **non** su schede né con traffico reale

La grafica è quella dei mock-up approvati (PC in diretta, PC con storico e dettaglio, mobile in diretta, mobile offline, mobile con legenda).

- `site/mappa.html`: la pagina (Leaflet + OSM, **Leaflet incluso** in `site/vendor/leaflet/`, licenza BSD-2, nessuna dipendenza da CDN). Versione scelta da `?v=pc` o `?v=mobile`, altrimenti automatica (schermo stretto o tocco). Altri parametri: `seed=` (stessi dati), `speed=` (più veloce), `anim=0` (senza pulsazione), `offline=1` (parte in vista offline), `r=` (raggio di ascolto offline in km, 15 di base).
- `site/mappa-core.js`: logica senza DOM: dal rapporto di una trasmissione (`src`, `hops`, `internet`, `tx_nodes`, `dst`, `dst_node`, `q`) calcola **tratti** (radio/Internet) con la loro **qualità** (radio: RSSI e SNR; Internet: datagrammi persi su totale) e **ruoli** (trasmette, ripete, entra in rete = verde come RX del reflector, voce in uscita = rosso come TX), `localReport` (come vede una trasmissione un telefono senza Internet), locatore a 6 caratteri, distanza. Il formato del rapporto è quello che dovrà produrre il collettore sul reflector.
- `site/mappa-sim.js`: simulatore con nominativi **finti** (I0...), 4 nodi (uno senza Internet), 5 mobili in lenta deriva, un reflector; produce voce in rete, voce solo radio, testo, V3 via nodo e V3 via Internet, con qualità inventata dalla distanza.
- **PC:** mappa + pannello (stato ONLINE/OFFLINE/REPLAY, trasmissione in corso con SNR e pacchetti persi, legenda, filtri, elenco stazioni con locatore, registro). **Storico:** barra del tempo degli ultimi 10 minuti (tacche viola = via Internet, blu = solo radio); scegliendo una trasmissione (tacca o registro) si vede il dettaglio **tratto per tratto** con mezzo e qualità e il tasto ▶ la riproduce tratto dopo tratto; "Diretta" riporta al vivo. Finestra della stazione con tipo, posizione, locatore, collegamento al reflector, ultimo ascolto.
- **Mobile:** mappa a tutto schermo, in alto lo stato (ONLINE, Internet, SIM = dati simulati, GPS), scheda in basso con la trasmissione in corso, filtri "Tutte / Solo Internet" e **Legenda** che apre la scheda grande (legenda, "mostra tutti i nominativi", "meno animazioni", elenco delle stazioni). Nominativi sulla mappa solo per le stazioni coinvolte.
- **Offline (simulato):** tocco su ONLINE (o `offline=1`). Banner scuro, **posizione propria** (punto blu, GPS simulato), reflector e tratti Internet spariti, **nodi tratteggiati** (posizione dalla rubrica della zona, finché non ascoltati), i mobili compaiono solo dopo averli sentiti, tratte solo radio, RSSI calcolato dalla distanza. È una **simulazione della vista della fase 4**: non dimostra nulla sulla scheda (resta da verificare quali frame ascoltati la scheda passa al telefono, §7).
- Prove: `node tests/map/test_mappa_core.js` (36 verifiche su nucleo, simulatore, replay, qualità, vista locale) e `node tests/page/run_mappa.js site [cartella-screenshot]` (Playwright: vista PC e mobile, colori, tratteggio Internet, qualità, filtro, replay e dettaglio, scheda mobile, offline, nessun errore JS; i tile OSM sono bloccati nella prova).
- **Limiti noti del prototipo:** nessun dato reale; il reflector ha una posizione inventata (nella rete vera potrebbe non averne una dichiarata: da decidere come disegnare i tratti Internet); i tile OSM si caricano dalla rete (i pacchetti offline veri sono la fase 4); non provato su un telefono vero; il replay riproduce l'ordine dei tratti, non i tempi reali.

Ogni fase dovrà dichiarare cosa è provato su scheda, cosa solo sul PC e cosa riferito dall'operatore ([prove.md](https://github.com/IU5HJU/VoLoRa/blob/main/docs/prove.md)).

## 9. Decisioni e domande aperte

**Decisioni dell'autore (07/12/2026):**
1. **Collettore dentro il reflector** (il reflector V3 compatibile): estende `/status.json`, nessuna modifica ai nodi né ai pacchetti v2.
2. **Posizione del mittente nel `/status.json` pubblico** (sola lettura, come la pagina pubblica già in uso).
3. **Ripetitore come un solo oggetto** sulla mappa: RX e TX si distinguono dal colore (verde entra in rete, rosso voce in uscita), come nella pagina del reflector.
4. **Tag dei nodi per l'offline: rubrica nel pacchetto zona** (costo radio zero); niente posizione nel beacon.

**Ancora aperte:**
1. Per la voce v2 (broadcast) basta l'**albero** mobile → nodo → reflector → nodi TX, o si vuole indicare un destinatario (gruppo/QSO)?
2. Quali frame **ascoltati** la scheda mobile può passare al telefono via BLE (RSSI, salti, posizione)?
3. Il **reflector** non ha una posizione dichiarata: dove si disegna sulla mappa (posizione del server, o un simbolo fuori mappa)?
4. Si parte con la fase 2 (collettore sul reflector) o con la versione mobile reale (fase 3)?

## 10. Richieste del 07/12/2026: mappa nell'APK e sulla pagina del reflector

**Richieste dell'autore.** (a) La mappa è **online sulla pagina del reflector**, di **sola visualizzazione per il pubblico**, e **scaricabile come APK**; se non ci sono problemi di convivenza va **dentro l'APK esistente** che gestisce gli invii della mobile. (b) Il **mittente**, lanciato l'invio di un'immagine, **segue sulla mappa la negoziazione e tutte le fasi della consegna**, con i dati che già arrivano all'app via Bluetooth. (c) Chi **riceve la richiesta in voce** («qualcuno vuole inviarti un'immagine») preme **SI**: appena la mobile si riavvia ed è pronta a ricevere, **l'app si porta da sola sulla mappa** e mostra le informazioni. (d) Lo **zoom si ridimensiona da solo** per mostrare sempre le **mobili e i nodi che partecipano** all'invio.

**Convivenza nell'APK: nessun ostacolo trovato, tre punti da rispettare.**
- *Peso:* Leaflet è già incluso (~150 kB) e la pagina del telefono è di 65 kB: il guscio Capacitor non cambia, nessun nuovo plugin. La mappa è una sezione in più di `site/telefono.html` (come «2b. Testi predeterminati»), con lo stesso strato `ble-shim.js`.
- *Bluetooth:* la mappa **non genera traffico BLE**: legge gli eventi che la pagina già decodifica (`E_PHASE`, `E_PROGRESS`, `E_DONE`, `E_RX`, `E_RADIO`, `E_DIAG`). Non può rallentare i blocchi `E_PULL`/`data_in`.
- *Batteria e schermo:* durante un invio lungo lo schermo resta acceso (`KeepAwake`): la mappa non anima di continuo (solo a ogni evento, pulsazione spenta di base) e ridisegna solo ciò che cambia. La mappa si dimensiona quando la sezione diventa visibile (`invalidateSize`), altrimenti Leaflet resta a dimensione zero.
- *Riavvio della mobile (passo SI):* il collegamento BLE cade e l'app **si ricollega da sola** (c'è già: `S.wanted`/`S.reconnecting`). La mappa si apre quando, dopo la riconnessione, arriva `E_RADIO` con modo **dati V3** (ascolto), e passa a «ricezione in corso» appena arriva `E_RX`.

**L'unico vero vincolo: oggi la scheda non manda al telefono le posizioni degli altri.** `E_PHASE` porta fase, gradino, livello e conteggi; `E_RX` il nominativo del mittente, tipo, dimensione e CRC. Le posizioni dei partecipanti (OFFER, POLL-REPLY: 7 byte) la scheda **le riceve ma non le gira all'app**; il telefono conosce solo la **propria** (`C_POSITION`) e il nominativo digitato per destinatario e nodo. Servono quindi i punti sulla mappa:
- **Proposta: nuovo evento `E_PEER` (scheda → telefono), solo osservazione**: `[ruolo, lunghezza nominativo, nominativo, posizione (7 byte, come C_POSITION)]`, ruoli: 0 mittente, 1 destinatario, 2 nodo (VIA), 3 altro partecipante (CQ). Mandato la prima volta che la scheda conosce la posizione di uno di essi e a ogni cambio. Richiede una modifica al firmware (`main_mobile.cpp`, `ble_bridge.h`) e al simulatore (`tools/ble_bridge.py`); nessuna modifica al protocollo radio né alla v2.
- *Senza firmware:* si possono usare solo posizioni **già note all'app**: la rubrica della zona (nodi) e, con Internet, il `/status.json` del reflector. Il destinatario in movimento non ci sarebbe.

**Seguire l'invio sulla mappa (mittente).** Tratti disegnati dalla negoziazione: mittente → (nodo VIA) → destinatario; la linea è tratteggiata in attesa di HELLO, piena a trasferimento in corso, e segnata «via Internet» se il nodo lo usa (NET acceso). Le fasi di `E_PHASE` (1 HELLO, 2 misura, 3 cambio gradino, 4 prova, 5 trasferimento, 6 risincronizzazione) si leggono su un indicatore sotto la mappa, con gradino (R0-R2 FSK evidenziato), livello, percento e secondi mancanti. Esito `E_DONE` (consegnato, fallito, annullato) e `E_DIAG` (es. 102 «il destinatario ha risposto NO», 103 «nessuna risposta») in chiaro.

**Ricezione.** Dopo SI: «In attesa di un invio» (nodi della zona, posizione propria); con `E_RX` compare il mittente (e il nodo, se c'è) e la tratta in ricezione. **Da verificare sul firmware:** `E_PHASE` è oggi mandato **solo dal lato mittente**; per il ricevente restano `E_RX`, `E_PROGRESS`/`E_DONE`, da controllare se bastano per mostrare i passaggi.

**Zoom automatico.** `fitParticipants()`: l'insieme dei partecipanti (io, destinatario, nodo, mittente, ripetitori) con un margine; ricalcolato **a ogni nuovo partecipante** o cambio di posizione, **senza animazione** (le animazioni di Leaflet scartano il ricentramento se un'altra è in corso, come visto nel prototipo) e **sospeso se l'utente sposta o zooma la mappa**, con un pulsante «Ricentra». Con un solo partecipante noto resta centrata su di lui a zoom fisso.

**Pagina pubblica del reflector (sola visualizzazione).** La pagina pubblica è servita dal reflector (`vlreflector_public.h`, senza librerie esterne): la mappa va **incorporata nel suo binario** (HTML, JavaScript e Leaflet inclusi, niente CDN) e letta da `/status.json` esteso con posizione e tratte (decisione 07/12/2026). Resta un'**unica pagina in sola lettura**: nessun comando, nessun invio, solo GET, 404 su tutto il resto (le regole della pagina pubblica non cambiano). Il reflector V3 compatibile è il posto della modifica (`reflector/`, patch sulla v2): **la v2 non si tocca**. Scaricamento dell'APK: collegamento dalla stessa pagina all'APK già pubblicato dal sito (`app/VoLoRa-V3.apk`).

**Un solo codice.** `mappa-core.js` (tratti, ruoli, fit dei partecipanti) è lo stesso per la pagina del reflector, la mappa del telefono e il prototipo: cambia solo l'**origine dei dati** (rapporti del reflector oppure eventi BLE) e se è consentito interagire.

## 11. Stato della realizzazione nell'app (07/12/2026)

**Fatto (provato sul PC con la scheda finta e Playwright):** sezione «Mappa» in `site/telefono.html` (quindi anche nell'APK), logica in `site/mappa-app.js` (inquadratura dei partecipanti senza animazione, ferma dopo un gesto dell'utente, pulsante «Ricentra») e `site/mappa-core.js` (decodifica posizione a 7 byte e locatore); l'app segue le fasi `E_PHASE`, l'avanzamento e la fine dell'invio; in ricezione si apre da sola quando, dopo il riavvio della scheda, il Bluetooth si ricollega con la radio in modo Dati (`E_RADIO` 3 entro 2 minuti dalla caduta) e mostra il mittente quando arriva `E_PEER`.

**Fatto nel firmware, NON provato su schede e non compilato dai test PC (`main_mobile.cpp` è solo per la scheda):** evento `E_PEER 0x94`, mandato dal ricevente quando inizia a ricevere un oggetto con posizione nell'OFFER (`docs/ble-telefono.md`).

**Posizione del destinatario e dei nodi (decisione del 07/12/2026):** la risposta all'HELLO porta la posizione di chi risponde (`F_POS` esisteva già nel formato). Fatto: `Receiver::setPosition`, risposta con posizione, accessori `Station::negPeerPos()` e simili, E_PEER di ruolo 1 e 2 in `main_mobile.cpp`; provato sul PC con due stazioni simulate. Il nodo non la manda ancora (manca il QTH nel guscio del nodo).

## 12. Pagina pubblica sul reflector (07/12/2026)

**Fatto e provato sul PC:** `reflector/mappa.patch` (sulla v2 corrente, 2d78859) aggiunge al reflector: la pagina `/mappa` sulla porta pubblica (solo GET, un POST dà 405; Leaflet e pagina incorporati nel programma, nessun CDN; le tessere vengono dal server OpenStreetMap del browser, CSP limitata a `tile.openstreetmap.org`), la posizione di nodi (QTH dichiarato) e stazioni in `/status.json` (`lat`, `lon`), e l'opzione `--public-apk URL` che mostra il pulsante «Scarica l'app». La pagina (`reflector/mappa_pubblica.html`) si inquadra sui partecipanti, si ferma se l'utente muove la mappa («Ricentra»), segnala la tratta Internet e mostra i nominativi solo come testo (prova con un nominativo contenente HTML). Costruzione: `reflector/build_mappa.sh <cartella> <v2 corrente>`; prove: `node tests/page/run_mappa_reflector.js`. Compilato e provato con `curl` su un reflector vero (pagina, Leaflet identico al file, 405, CSP, `apkUrl`).

**Non provato:** le posizioni in `/status.json` con nodi e stazioni veri collegati (la prova usa un `/status.json` finto): serve un nodo con NODESSID e QTH e una stazione con posizione nel pacchetto di inizio.

**Scelta (a) fatta il 07/12/2026:** il submodule `third_party/VoLoRa-v2` passa alla v2 corrente (2d78859, con le posizioni di stazioni e nodi) e `reflector/v3.patch` è rifatta su quella versione (5 blocchi applicati dopo il solo spostamento di riga, quattro riscritti a mano nei punti cambiati: `reflector_core.h/.cpp`, `vlreflector.cpp`, pagina di amministrazione). `reflector/build.sh` ora copia tutta la v2, applica `v3.patch` e `mappa.patch`, genera la pagina e compila (`make build/vlreflector`). Provato sul PC: `test_reflector_v3` 41 controlli, `test_reflector_core` 133 e `test_node_link` 76, tutti senza errori (con ASan e UBSan); la v2 non cambia comportamento. L'interoperabilità con i vlnode veri su socket UDP (`tests/interop/test_reflector_cpp.py`) passa tutta (vlnode veri della v2, richieste in voce, busta V3, esito, 64 kB, colonna V3 nella pagina di amministrazione).

## 13. Collettore dei percorsi V3 sul reflector (07/12/2026)

`reflector/collettore.patch` (terza patch, dopo `v3.patch` e `mappa.patch`): ogni busta V3 instradata dal reflector lascia una riga (`ReflectorCore::recentV3Routes()`, le ultime 10): nominativo del mittente e del destinatario (decodificati dal formato compatto), nodo da cui la busta è entrata, nodo a cui è uscita (0 = destinatario non trovato o busta rifiutata per TTL) ed esito. `/status.json` pubblico li riporta in `routes` (solo nominativi e nomi dei nodi, mai il contenuto), e la pagina `/mappa` li disegna come tratta Internet tratteggiata fra i due nodi, con l'esito nell'elenco. Provato sul PC: `test_reflector_v3` 43 controlli (i due nuovi sul collettore), prova della pagina con percorsi finti, JSON verificato su un reflector avviato. **Limiti:** il reflector non conosce la posizione del mittente di una busta (sta nel frame interno, non si decodifica): la tratta va da nodo a nodo, non da stazione a stazione; i percorsi della voce V2 restano quelli già visibili in `talking`.

## 14. Rubrica della zona per la mappa senza Internet (07/12/2026)

**Fatto e provato sul PC:** formato `vl-rubrica-1` (`{ formato, zona, nodi: [{ call, label, lat, lon }] }`); `tools/rubrica_da_reflector.py` la prepara dal `/status.json` pubblico di un reflector (solo nodi con posizione dichiarata); la sezione «Mappa» dell'app la carica da file (controlli sul formato, ricordata nel telefono, tasto «Togli la rubrica»), disegna i nodi tratteggiati senza spostare lo zoom e piazza dal nominativo il destinatario che si sta scrivendo (finché la risposta HELLO non porta la posizione vera) e il mittente di un invio in arrivo (poi corretto da `E_PEER`). Prove: `tests/map/test_mappa_core.js` (45), `tests/sim/test_rubrica.py`, `tests/page/run_telefono.js`.

**Non fatto:** le **tessere della mappa** offline. Le tessere vanno prodotte da un estratto OpenStreetMap (non si scaricano in massa dal server, Tile Usage Policy) e servite al telefono: oggi la mappa offline mostra stazioni, tratte e rubrica su sfondo vuoto. Serve decidere il formato (raster MBTiles con Leaflet, oppure PMTiles) e dove si distribuisce il pacchetto. La rubrica non è ancora distribuita dal reflector (il bit di capacità «annuncio della rubrica» di `reflector-v3.md` §4 non è stato esaminato come veicolo).

## 15. Tessere della mappa senza Internet (07/12/2026)

**Decisioni (IU5HJU):** raster **MBTiles** con Leaflet; pacchetto distribuito dal **sito del progetto** e importato dall'app.

**Fatto e provato sul PC:** `tools/tessere_zona.py` crea (`crea cartella-z-x-y zona.mbtiles --nome ...`) e controlla (`controlla zona.mbtiles`: metadati, zoom, riquadro, peso, attribuzione «© OpenStreetMap contributors» obbligatoria) un MBTiles in schema TMS; `site/mappa-tiles.js` lo legge nel telefono con sql.js 1.17 (incluso in `site/vendor/sqljs/`, licenza MIT, circa 750 kB), lo ricorda in IndexedDB e lo disegna come livello Leaflet al posto delle tessere di OpenStreetMap; la sezione «Mappa» ha il caricamento da file, il download da un indirizzo (per esempio `zone/toscana.mbtiles` sul sito), l'interruttore «Usa la mappa scaricata» e «Togli il pacchetto». Prove: `tests/sim/test_tessere.py`, `tests/page/run_telefono.js` (pacchetto di 86 tessere: disegnate dal pacchetto, **zero richieste a OpenStreetMap**, file sbagliato rifiutato).

**La guida passo-passo è in [mappa-pacchetto-zona.md](mappa-pacchetto-zona.md)** (con `tools/tessere_scarica.py`, che scarica da un server di tessere locale e rifiuta i server di OpenStreetMap). Riassunto:

**Come si prepara un pacchetto (sul PC dell'autore, non qui):**
1. estratto della regione da Geofabrik (`.osm.pbf`);
2. tessere raster z/x/y.png con un generatore a scelta (tilemaker con stile raster, mapnik, o QGIS «Genera tessere XYZ»), zoom 5-13 per una regione, 5-15 per una provincia;
3. `python3 tools/tessere_zona.py crea cartella zona.mbtiles --nome "Toscana"` e poi `controlla`;
4. si mette il file in `site/zone/` (pubblicato con il sito) e si scrive l'indirizzo nell'app.

**Limiti dichiarati:** l'app tiene il pacchetto **in memoria**: oltre circa 150 MB non è prudente sui telefoni piccoli (il controllo lo segnala). Il generatore di tessere non c'è in questo repository e **questa sessione non ha potuto produrre tessere vere** (nessun accesso a Geofabrik, nessun renderer): la prova usa tessere colorate finte. Il peso reale di una regione e la leggibilità delle strade a zoom 13 sono da vedere con un pacchetto vero. Il pacchetto non porta la rubrica (file separato `rubrica-zona.json`). Non provato su Android: il caricamento del `.wasm` di sql.js nel WebView dell'APK va verificato (tesserino 1 del piano di prova).


## 11. Tracce delle stazioni (12/12/2026, richiesta dell'autore: come aprs.fi)

**Decisioni dell'autore:** si traccia **la mia stazione e quelle sentite**; i punti restano **1 ora** (selettore: 15 minuti, 1 ora, 6 ore, sempre) e **sfumano** con l'età; le tracce **restano nel telefono** (`localStorage`, mai su un server); si disegna una **retta fra i punti**, un cerchietto per punto (toccandolo: nominativo, ora, «N min fa») e il nominativo sull'ultimo punto.

- `site/mappa-tracce.js`: logica senza mappa (punti, finestra, limiti, salvataggio, caricamento controllato). Un punto a meno di 10 m dall'ultimo e a meno di un minuto non si aggiunge; al massimo 400 punti per stazione e 40 stazioni.
- `site/mappa-app.js`: disegno (`addTrack`, `setTrackWindow`, `clearTracks`, `loadTracks`); un ridisegno ogni 30 s fa sfumare i punti vecchi anche senza punti nuovi. Senza partecipanti a un invio, la mappa si inquadra sulle tracce.
- **Da dove arrivano i punti:** la **mia** traccia dai punti del GPS del telefono mandati alla scheda; le **altre** dai testi ricevuti (`E_TEXT_RX` porta ora i 7 byte della posizione) e dall'evento `E_PEER` di un invio. **La voce, i CQ e i BEACON non arrivano al telefono**: finché la scheda non li gira al telefono, le tracce di chi parla in voce non si disegnano. Se si vuole, è un passo del firmware (nuovo evento BLE con nominativo e posizione di ogni frame sentito).
- Provato sul PC: `node tests/page/run_tracce.js` (logica) e la pagina del telefono (`run_telefono.js`: la mia traccia, il mittente di un testo, la finestra, la cancellazione). **Mai provato in movimento con schede e telefono veri.**

**Mappa pubblica del reflector (`reflector/mappa_pubblica.html`, stessa richiesta, 12/12/2026):** anche qui le stazioni che parlano lasciano una traccia (rette fra i punti, un cerchietto per punto, sfumatura, selettore 15 minuti / 1 ora / 6 ore / sempre, pulsante «Cancella»). La logica è la stessa (`site/mappa-tracce.js`): `reflector/gen_map_header.py` la mette dentro la pagina (marcatore `<!--TRACCE-->`), quindi non c'è nessun file in più da servire e la patch del reflector non cambia.
**Limite:** `/status.json` dà solo chi parla **adesso**. I punti si raccolgono **mentre la pagina è aperta** e restano nel browser di chi guarda (`localStorage`): chi apre la pagina oggi non vede il percorso di ieri. Una **storia sul reflector** (il server tiene gli ultimi punti di ogni stazione e li mette in `/status.json`) è un passo a parte: serve una modifica della patch C++ (`reflector/*.patch`; l'infrastruttura v2 non si tocca). Provato sul PC (`node tests/page/run_mappa_reflector.js`); mai provato su un reflector vero.
