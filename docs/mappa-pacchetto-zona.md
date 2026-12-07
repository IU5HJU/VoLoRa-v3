# Come produrre il pacchetto di mappe per l'uso senza Internet

Guida pratica (07/12/2026). Serve **una volta per zona**, sul PC, non sul telefono. Il risultato è un file `.mbtiles` che si carica nella sezione «Mappa» dell'app (o si mette sul sito del progetto).

> **Provato** in questo repository: `tools/tessere_scarica.py` e `tools/tessere_zona.py` (con tessere finte e un server locale finto), la lettura del pacchetto nell'app sul PC. **Non provato**: il server di tessere con OpenStreetMap vero (i comandi Docker sotto vengono dalla documentazione del progetto `overv/openstreetmap-tile-server`, **controllali sulla sua pagina prima di usarli**), e il pacchetto sul telefono Android.

## Perché non si scarica da openstreetmap.org
I server `tile.openstreetmap.org` non ammettono il download di una zona intera (Tile Usage Policy): serve ai volontari che ci stanno dietro. Per questo `tools/tessere_scarica.py` **rifiuta** quegli indirizzi. Le tessere si disegnano da soli, partendo dai dati OpenStreetMap, che sono liberi (licenza ODbL, obbligo di citare «© OpenStreetMap contributors»: il pacchetto la porta nei metadati e l'app la mostra).

## I quattro passi

**1. I dati della zona.** Scarica da Geofabrik (`download.geofabrik.de`) l'estratto della tua regione in formato `.osm.pbf` (per l'Italia ci sono le macro-zone nord-ovest, nord-est, centro, sud, isole). File di centinaia di MB: più piccola la zona, più veloce tutto.

**2. Un server di tessere tuo, sul PC.** La strada più semplice è Docker con l'immagine `overv/openstreetmap-tile-server` (stile OSM standard):
```
docker volume create osm-data
docker run -v /percorso/assoluto/centro-latest.osm.pbf:/data/region.osm.pbf -v osm-data:/data/database/ overv/openstreetmap-tile-server import
docker run -p 8080:80 -v osm-data:/data/database/ -d overv/openstreetmap-tile-server run
```
L'importazione richiede diversi GB di memoria e da decine di minuti a ore, secondo la zona. Quando ha finito, `http://localhost:8080/tile/5/16/10.png` deve restituire un'immagine. (In alternativa va bene qualunque altro tuo programma che serva tessere XYZ da dati OSM, per esempio QGIS o mapnik: lo strumento vuole solo un indirizzo con `{z}`, `{x}`, `{y}`.)

**3. Scarica le tessere dalla tua copia locale.** Prima la stima, che non scarica nulla e dice quante tessere sono e quanto pesano:
```
python3 tools/tessere_scarica.py --url http://localhost:8080/tile/{z}/{x}/{y}.png \
    --bbox 10.6,43.2,11.8,44.4 --zoom 5-13 --out tessere --stima
```
`--bbox` è ovest,sud,est,nord in gradi. Poi lo scarico vero, senza `--stima`; per un pacchetto più leggero (circa la metà) aggiungi `--jpg 70`:
```
python3 tools/tessere_scarica.py --url http://localhost:8080/tile/{z}/{x}/{y}.png \
    --bbox 10.6,43.2,11.8,44.4 --zoom 5-13 --out tessere --jpg 70
```
Le tessere già scaricate non si riscaricano: si può interrompere e riprendere.

**4. Costruisci e controlla il pacchetto.**
```
python3 tools/tessere_zona.py crea tessere toscana.mbtiles --nome "Toscana" --formato jpg
python3 tools/tessere_zona.py controlla toscana.mbtiles
```
`controlla` segnala se manca l'attribuzione o se il file supera circa 150 MB.

## Quanto grande e che zoom
- L'app tiene il pacchetto **in memoria**: resta sotto circa **150 MB**. Se la stima è più grande: restringi il riquadro o abbassa lo zoom massimo.
- Zoom 5-9 mostra regioni e province, 10-12 le strade principali, 13 la rete stradale, 14-15 i dettagli (le tessere crescono di 4 volte a ogni livello). Per un invio in mobilità bastano di solito 5-13.
- Con il pacchetto caricato l'app non chiede più nulla a OpenStreetMap: sopra lo zoom massimo del pacchetto le tessere si ingrandiscono (più sfocate).

## Metterlo sul telefono
- **A mano:** copia `toscana.mbtiles` sul telefono; nella sezione «Mappa» → «Mappa scaricata» scegli il file.
- **Dal sito del progetto:** metti il file in `site/zone/` (si pubblica con il sito) e nell'app scrivi l'indirizzo, per esempio `zone/toscana.mbtiles`, poi «Scarica».
- La **rubrica dei nodi** è un file a parte (`tools/rubrica_da_reflector.py`): il pacchetto di tessere e la rubrica si caricano separatamente.

## Sul PC del reflector con poco spazio (caso PRAIM, 07/12/2026)

Situazione: Linux, SSD quasi pieno, disco USB **meccanico** usato per il backup.

**Produzione: non sul disco USB meccanico.** L'importazione dei dati OSM in PostgreSQL/PostGIS fa moltissimi accessi sparsi al disco: su un disco meccanico via USB sarebbe molto lenta (non l'ho misurato, ma è il collo di bottiglia noto di quel lavoro). Meglio produrre il pacchetto **su un altro PC con un SSD** (anche solo per qualche ora) e portare su PRAIM soltanto il file `.mbtiles`, che pesa qualche decina di MB. Dopo la produzione si cancellano database e immagine Docker.

**Distribuzione: dal reflector stesso, senza porte né servizi in più (scelta del 07/12/2026).** Gli scaricamenti saranno rari (una volta scaricata, la mappa resta sul telefono), quindi il reflector serve i pacchetti **sulla sua porta pubblica già in HTTPS**, con lo stesso certificato e la stessa porta esterna 443 della pagina: niente router da toccare, niente secondo servizio, niente permessi da cambiare sulla chiave. Si attiva con un'opzione in più, `--zone-dir`, sulla riga di comando del reflector (la patch è `reflector/zone.patch`, il modulo `reflector/zone_files.h`):
```
vlreflector ... --public-web 8443 --public-tls-cert ... --public-tls-key ... --zone-dir /mnt/usb/zone
```
- Nell'app («Mappa → pacchetto di zona → indirizzo») si scrive `https://volora.iu5hju.it/zone/toscana.mbtiles` e «Scarica». L'elenco dei file disponibili è su `https://volora.iu5hju.it/zone/indice.json`.
- Si servono in sola lettura solo i file `*.mbtiles` e `rubrica*.json` direttamente nella cartella (nessun altro file, nessuna sottocartella, nessun `..`), con ripresa del download se si interrompe.
- **Il reflector non si ferma durante i download:** ogni scaricamento ha un thread suo e al massimo 2 sono in corso insieme (il terzo riceve 503 «riprova fra poco»); il ciclo che gestisce voce e nodi non aspetta mai. Un client che sparisce libera il posto in al massimo 10 secondi.
- Disco USB scollegato o in sospensione: la cartella assente dà 503 con «riprova fra 60 secondi», il reflector va avanti. Il rinnovo del certificato non richiede nulla di più: la porta è quella del reflector, già gestita da `tools/certificato-https.sh`.
- **Il file `.mbtiles`** si copia nella cartella a mano (`scp`, chiavetta); non si deve fare nulla sul reflector oltre a riavviarlo una volta con l'opzione nuova. Non cambiano il protocollo né i nodi: la v2 non si modifica, è una patch alla sola pagina pubblica, come la mappa.

**Alternativa: `tools/server_zone.py`** (un file Python, nessuna dipendenza) per chi non ha un reflector sul PC o vuole un'altra porta: stesse regole, con `--porta`, `--cert`, `--chiave`; con SIGHUP rilegge il certificato rinnovato. Su Prime **non serve**: se lo si usasse, la chiave in `/var/lib/vlreflector/ssl/` è leggibile solo dall'utente `vlreflector` (il servizio va lanciato con quell'utente) e servirebbe una seconda porta esterna. Esempio di unità systemd, non provata su Prime:
```
[Service]
User=vlreflector
ExecStart=/usr/bin/python3 /percorso/volora-v3/tools/server_zone.py --cartella /mnt/usb/zone --porta 8444 --cert /var/lib/vlreflector/ssl/NOME.pem --chiave /var/lib/vlreflector/ssl/NOME.key
ExecReload=/bin/kill -HUP $MAINPID
```

**HTTPS obbligatorio.** L'APK è servito in HTTPS e non ammette contenuti misti (`allowMixedContent: false`): un indirizzo `http://` non scarica. La pagina del reflector è già in HTTPS. Il server manda `Access-Control-Allow-Origin: *`, che l'app richiede perché la pagina e il pacchetto hanno origini diverse.

**Rischi da tenere d'occhio:** la banda in uscita di casa (100 MB per telefono: con 20 Mbit/s in uscita circa 40 secondi); il disco USB che va in sospensione al primo accesso (qualche secondo di attesa); con il reflector che serve i file, i download passano dalla stessa porta della pagina pubblica (solo i file ammessi, al massimo 2 insieme).

*Provato sul PC:* `tests/interop/test_zone_reflector.py` (reflector vero in HTTPS con certificato di prova: elenco, file da 40 MB identico, ripresa, file non ammessi e tentativi di uscire dalla cartella, 503 oltre 2 scaricamenti, **pagina pubblica che risponde subito mentre due download sono fermi**, cartella assente, servizio spento senza `--zone-dir`) e `tests/sim/test_server_zone.py` per l'alternativa Python. *Non provato:* su Prime con il disco USB vero e il certificato vero, e il download da un telefono Android.
