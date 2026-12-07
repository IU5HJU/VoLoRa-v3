# Piano di prova su schede vere: mappa nell'app (07/12/2026)

Tutto ciò che segue è **provato solo sul PC** (scheda finta, due stazioni simulate): il codice di `firmware/v3/src/main_mobile.cpp` non è compilato dai test PC. Questa è la lista di cosa verificare sul campo, nell'ordine. Per ogni prova: esito (sì/no), versione del firmware, note.

## Occorrente
- Due schede mobili V3 (T-Beam o Heltec) con firmware compilato da questo branch, ciascuna con il proprio telefono e l'APK costruito da questo branch (`app/`).
- Posizione nota a entrambe: GPS del telefono (permesso concesso) oppure locatore fisso.
- Per le prove 5-6: un nodo V3 e un reflector costruito con `reflector/build.sh` (opzione `--public-apk`).

## A. Una mobile, due telefoni (senza nodo)
1. **Compilazione**: il firmware `mobile_*` si compila con le modifiche (`E_PEER`, `Station::setPosition`, risposta HELLO con posizione). Se non compila: è la prima cosa da correggere.
2. **Risposta HELLO con posizione**: invia un testo o un'immagine piccola da A a B. Sul registro seriale di A deve comparire il destinatario con la sua posizione; sul telefono di A la sezione «Mappa» mostra **io** e **il nominativo di B** al posto giusto (quello del GPS di B). *Atteso:* E_PEER ruolo 1.
3. **Ricezione**: su B, la mappa si apre da sola quando arriva l'OFFER e mostra A (E_PEER ruolo 0). *Atteso:* nessun intervento sull'app di B.
4. **Voce → SI → mappa**: B in modo Voce; A chiede di inviare un'immagine; B preme SI; la scheda di B si riavvia; il telefono di B si ricollega e la mappa si apre da sola «Pronto a ricevere», poi mostra A. *Atteso:* la mappa compare entro pochi secondi dal riavvio, senza toccare nulla. **Punto critico**: la finestra di 2 minuti dalla caduta del Bluetooth; verificare i tempi reali del riavvio.
5. **Zoom**: durante i trasferimenti le due stazioni restano nell'inquadratura; muovendo la mappa a mano lo zoom si ferma; «Ricentra» lo riprende. Verificare con lo schermo spento/acceso (KeepAwake).

## B. Con un nodo
6. **Via nodo** (`docs/modalita-invio-v3.md`): A invia a B passando dal nodo. Il nodo **non** manda ancora la posizione (manca il QTH nel firmware del nodo): *atteso:* E_PEER ruolo 2 assente, sulla mappa solo A; da annotare. Dopo la correzione del nodo: il nodo compare come ruolo 2.
7. **Rubrica**: carica `rubrica-zona.json` (`tools/rubrica_da_reflector.py`): i nodi compaiono tratteggiati; con la rubrica il destinatario scritto nel campo compare subito.

## C. Reflector
8. **Pagina pubblica**: `http://<reflector>:<porta pubblica>/mappa` mostra i nodi con posizione dichiarata (servono NODESSID e QTH sul nodo); durante una voce si colorano RX/TX e compaiono le tratte; il link APK compare con `--public-apk`. *Da verificare:* le posizioni in `/status.json` con nodi e stazioni veri (finora provate con dati finti).
9. **Percorsi V3** (`routes`): una busta fra due nodi V3 collegati compare come tratta Internet tratteggiata e nell'elenco.
10. **Le tessere**: la mappa online carica le tessere da OpenStreetMap con la CSP del reflector (nessun blocco nella console del browser).

## Cosa annotare sempre
RSSI/SNR dell'invio, durata del riavvio dopo il SI, se la mappa ha mostrato posizioni vecchie, consumo del telefono con la mappa aperta durante un invio lungo.
