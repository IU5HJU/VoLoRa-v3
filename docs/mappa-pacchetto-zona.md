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
