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

**Distribuzione: un server di file, non un server di mappe.** L'app scarica un file statico. Sul PC del reflector basta `tools/server_zone.py`, che serve in sola lettura i soli file `*.mbtiles` e `rubrica*.json` di una cartella (per esempio sul disco USB), con ripresa del download, un limite agli scaricamenti contemporanei e un 503 pulito se il disco è smontato:
```
python3 tools/server_zone.py --cartella /mnt/usb/zone --porta 8443 --cert fullchain.pem --chiave privkey.pem
```
Nell'app si scrive l'indirizzo, per esempio `https://nome-del-tuo-sito:8443/toscana.mbtiles`, e «Scarica». L'elenco dei file è su `https://.../indice.json`.

**HTTPS obbligatorio.** L'APK è servito in HTTPS e **non ammette contenuti misti** (`allowMixedContent: false`): un indirizzo `http://` non scarica. Serve un nome di dominio con un certificato valido; se la pagina pubblica del reflector è già in HTTPS (`tools/certificato-https.sh`, anche con Let's Encrypt) si **riusano gli stessi file** del certificato. Il server manda `Access-Control-Allow-Origin: *`, che l'app richiede perché la pagina e il pacchetto hanno origini diverse.

**Caso Prime (`volora.iu5hju.it`, reflector già in HTTPS).** Il reflector usa la porta esterna 443 (inoltrata alla 8443 interna), quindi il server di zona va su **un'altra porta esterna**, per esempio 8444 (router: 8444 → 8444 di Prime). Indirizzo nell'app: `https://volora.iu5hju.it:8444/toscana.mbtiles`. Il certificato è lo stesso del reflector (stesso nome di dominio). La chiave in `/var/lib/vlreflector/ssl/` è leggibile solo dall'utente `vlreflector`: il server di zona va quindi lanciato **con quell'utente** (non cambiare i permessi della chiave). Esempio di unità systemd (`/etc/systemd/system/vlzone.service`), **non provata su Prime**; sostituire `NOME` e i percorsi:
```
[Unit]
Description=VoLoRa server pacchetti di zona
After=network-online.target

[Service]
User=vlreflector
ExecStart=/usr/bin/python3 /percorso/volora-v3/tools/server_zone.py --cartella /mnt/usb/zone --porta 8444 --cert /var/lib/vlreflector/ssl/NOME.pem --chiave /var/lib/vlreflector/ssl/NOME.key
ExecReload=/bin/kill -HUP $MAINPID
Restart=on-failure

[Install]
WantedBy=multi-user.target
```
**Rinnovo del certificato:** con il segnale SIGHUP (`systemctl reload vlzone`) il server rilegge certificato e chiave senza fermarsi; se i file sono sbagliati resta il vecchio. Va aggiunto `systemctl reload vlzone` accanto al `systemctl reload vlreflector` nello script di rinnovo (`tools/certificato-https.sh` della v2, che non si modifica: aggiungere la riga all'hook di certbot sul PC). Senza ricarica, il certificato scaduto si nota solo al download.

**Rischi da tenere d'occhio:** la banda in uscita di casa (100 MB per telefono: con 20 Mbit/s in uscita circa 40 secondi); il disco USB che va in sospensione al primo accesso (qualche secondo di attesa); la porta aperta sul router per il server di file, che espone solo i file ammessi ma resta un servizio in rete in più.

*Provato sul PC:* `tests/sim/test_server_zone.py` (file ammessi e solo quelli, nessun accesso fuori dalla cartella, CORS, ripresa, limite, cartella assente, HTTPS con certificato di prova). *Non provato:* su PRAIM, con il disco USB vero e il certificato vero, e il download da un telefono Android; la ricarica del certificato è provata solo con certificati di prova.
