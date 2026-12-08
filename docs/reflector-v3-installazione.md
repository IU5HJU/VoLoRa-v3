# Reflector V3 sul server di casa: installare e aggiornare con un solo comando

Il server (Debian 12, disco di sistema da 2 GB quasi pieno) **non compila niente**: il programma `vlreflector` (v2 + patch V3: mappa, collettore delle tratte, pacchetti di zona) lo compila la CI di GitHub dentro un contenitore Debian 12 (job «Reflector V3 per Debian 12», artefatto `reflector-v3-debian12`) e il server lo scarica già pronto. La v2 non si modifica; i dati (`/var/lib/vlreflector`) e il servizio systemd restano quelli di prima.

## Una volta sola
1. Backup (vedi `/usr/local/bin/praim-backup.sh` del server; `/var/lib/vlreflector` è nell'elenco `/etc/praim-backup.list`) e copia del programma V2: `sudo cp -p /opt/vlreflector/vlreflector /opt/vlreflector/vlreflector.v2-standard`.
2. Portare lo script sul server: `scp reflector/aggiorna-reflector-v3.sh UTENTE@server:~/` e `chmod +x ~/aggiorna-reflector-v3.sh` (dopo la pubblicazione sul sito si scarica anche da `https://iu5hju.github.io/VoLoRa-v3/reflector/aggiorna-reflector-v3.sh`).

## Ogni aggiornamento: un comando
```
~/aggiorna-reflector-v3.sh
```
Scarica `reflector/vlreflector` e `SHA256SUMS` dal sito del progetto, controlla l'impronta, prova che il programma parta e abbia l'HTTPS, tiene `vlreflector.precedente`, ferma il servizio, copia, riavvia. **Se dopo il riavvio il servizio non è `active` rimette da solo il programma di prima.** Altre forme: `--file FILE --sha256 HASH` (file già scaricato), `--url INDIRIZZO`, `--prova` (solo i controlli), `--ripristina` (torna al programma di prima), `--ripristina-v2` (torna alla V2 standard).

## Prima della pubblicazione sul sito
Il programma esce come artefatto della CI (pagina del run su GitHub → Artifacts). Scaricarlo, copiarlo sul server e: `~/aggiorna-reflector-v3.sh --file ./vlreflector --sha256 <impronta del job>`.

## Provato / non provato
Provato sul PC: `tests/sim/test_aggiorna_reflector.py` (systemctl finto: aggiornamento, impronta sbagliata, senza HTTPS, già aggiornato, servizio che non riparte con ritorno automatico, ripristino, scaricamento da un indirizzo locale). Provato sul server vero (a mano, gli stessi passi): sostituzione del binario con le stesse opzioni, nodi ricollegati, pagina `/mappa` visibile. **Provato sul server vero (08/12/2026, da un client SSH su telefono):** `~/aggiorna-reflector-v3.sh` scarica dal sito del progetto (Pages pubblicato), la impronta SHA256 risulta corretta, il programma parte e ha l'HTTPS, viene tenuta la copia `vlreflector.precedente`, il servizio si ferma e riparte e risulta attivo con la versione nuova; nel registro compaiono la pagina di amministrazione (8080), la pagina pubblica (8443, certificato valido fino al 19/02/2027) e il collegamento APRS-IS. Lo script chiede la password di `sudo` (con un client senza terminale interattivo servirebbe `sudo` senza password o l'utente root). **Non provati:** `--ripristina` e `--ripristina-v2` sul server vero, il ritorno automatico con un servizio che non riparte (provato solo con systemctl finto).
