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
