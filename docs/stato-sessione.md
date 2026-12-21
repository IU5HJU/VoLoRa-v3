# Stato del progetto per ripartire con una sessione nuova (18/12/2026)

**A che cosa serve:** la sessione di lavoro del 16-18/12/2026 è diventata enorme. Questo file dice dove siamo, che cosa è deciso, che cosa è provato su schede e cosa no. Si legge dopo `CLAUDE.md`. Aggiornarlo a fine sessione.

## 1. Regole di lavoro con l'autore (IU5HJU)
- **Prime (server di casa):** PC di recupero con disco di sistema piccolo; ci girano il reflector VoLoRa e Flightradar24/dump1090. Per spazio e backup c'è un **disco USB meccanico**: **non va tenuto in rotazione inutilmente** (scritture raggruppate, niente scansioni periodiche). Il disco USB **non resta montato**: lo script `praim-backup.sh` lo monta su `/mnt/backup`, fa il backup, lo smonta e lo ferma; il disco di sistema è da 1,9 GB e **91% pieno** (179 MB liberi). **Mai scrivere sotto `/mnt/backup`.** Le coperture stanno in `/var/lib/vlreflector/coperture` con tetto di 40 MB (`docs/copertura-spazio-v3.md` §9).
- È **dislessico**: risposte **brevi**, frasi corte, elenchi. Italiano. Niente giri di parole.
- **Non prendere decisioni di progetto da soli:** si propone e si chiede. Errori già fatti: OTA via browser (respinto), correzione del protocollo su main senza chiedere.
- **Dire sempre cosa è provato su schede e cosa no.** «Provato» solo per ciò che l'autore conferma o sta nei log.
- Non rispondere alle notifiche automatiche dei task con messaggi inutili.
- «Controlla le CI» = `gh run list` + job non verdi. Errore Maven 429 dell'app Android: vedi `CLAUDE.md`.
- Dopo ogni modifica al firmware il codice delle schede **si compila solo in CI** (qui manca PlatformIO): scrivere con cura, controllare l'ordine delle dichiarazioni.
- Commit con le righe `Co-Authored-By` e `Claude-Session` dell'attribuzione; niente PR se non chieste.

## 2. Che cosa è fatto e come si prova
| Area | Stato | Dove |
|---|---|---|
| Nodo a riposo a R10, sveglia per la voce, tenuta, BEACON | **Provato su schede** (17/12) | `docs/hello-r10-nodo-v3.md` |
| Via libera (talk permit) O2, bip | Provato su schede | `docs/talk-permit-dmr-v3.md` |
| Invio via nodo con HELLO dati a R10 (opzione 13), ripiego a R5 | **Provato su schede** (6 foto, 17/12) | `hello-r10-nodo-v3.md` §22 |
| Fine sessione: nodo e mobile tornano a R10 subito | Su main, **da provare su schede** | §22.4 |
| MODE-SET: quarta ripetizione al gradino nuovo (ACK perso senza ricerca) | Su main, **da provare su schede** | §22.4 |
| Posizione automatica a R10 (modo Dati) | Su main, **mai provata su schede** (comando `POSAUTO`) | `docs/posizione-r10-v3.md` §9 |
| Posizione automatica in **voce standard** (uscita a R10 di 1,2 s) | **Provata su scheda** (log 18/12 e 19/12): un BEACON al minuto in movimento, 10 in 9 minuti; la mobile è sorda durante l'uscita. **Aperto:** in macchina (19/12) al reflector sono arrivati solo i primi 2 BEACON su 10 (causa non trovata) | `posizione-r10-v3.md` §9 |
| Il nodo raccoglie il BEACON di posizione (riga `[posizione]` sulla seriale) | Su main (18/12), provato solo sul PC | `docs/copertura-nodi-v3.md` §7 |
| Reflector: coperture dei nodi su disco (`--coverage-dir`), API `/copertura/...`, rotazione di 6 mesi | Scritto il 18/12, solo PC; menu **Coperture** nella mappa pubblica fatto; **prova reale riuscita il 18/12 alle 22:31** (R10: mobile → nodo → reflector di Prime → mappa; reflector con `--coverage-dir /var/lib/vlreflector/coperture`, tetto 40 MB); mancano i punti R5 e il controllo del file su disco (prima scrittura dopo le 23:17) | `copertura-nodi-v3.md` §7, `reflector/copertura.patch` |
| App: GPS a schermo spento | **Invio nativo provato su telefono (19/12):** con la pagina ferma fino a 35 minuti il servizio ha mandato una posizione al minuto alla scheda (100/102 riusciti), 702 fix vecchi scartati, niente raffica. Resta: invio doppio da fermo (la pagina deve dire «sono viva» a ogni fix) | `docs/app-sfondo-gps-v3.md` §6-§7 |
| Il nodo manda la posizione al reflector (REFL_POSIZIONE) e il reflector la mette nella traccia della mappa | Scritto il 18/12, **provato solo sul PC**; serve un nuovo firmware del nodo e `~/aggiorna-reflector-v3.sh` | `copertura-nodi-v3.md` §7, `reflector/posizioni.patch` |
| BEACON dell'ora a R10 dal nodo a riposo | Su main, da provare | §9 posizione |
| OTA autonoma del nodo (modalità aggiornamento, riavvio) | **Provata su scheda** (551→552, 562) | `docs/ota-nodo-v3.md` §12 |
| Tasti OTA bloccati durante la prova | Su main | `ota-nodo-v3.md` §12 |
| Reflector: tolleranza 5 % sulle perdite in radio | CI verde; **non ancora attivato** sul server (`~/aggiorna-reflector-v3.sh`) | `reflector/qualita.patch` |
| Misura del ciclo e della RAM (`[misura] ciclo`) | **Letta su scheda** (ciclo sano) | §22.5 |
| Watchdog del ciclo (60 s), riavvio se 10 minuti senza Wi-Fi valido | Su main, **mai scattato** | §22.6 |
| Autocontrollo del server web, riga `[RAM]` | Su main, non provato | §22.7 |
| Archivio delle foto in `/archivio`, «Elimina», solo le ultime 10 foto | Su main, **mai provato su scheda** | `docs/guida-nodo-v3.md` (fondo) |
| Indirizzo della pagina sull'OLED del nodo | Su main, non provato | `node_display.h` |
| Diario della posizione dell'app (GPS a schermo spento) | Su main, **mai provato su telefono** | `docs/app-sfondo-gps-v3.md` |

## 3. Il blocco del nodo (aperto)
- Il nodo si è piantato fuori rete (router non lo vedeva) e ha richiesto il reset a mano: **causa non trovata**. Un'altra volta la «pagina irraggiungibile» era solo l'indirizzo cambiato (DHCP: da .168 a .167).
- Dato misurato: **minimo della RAM sceso a 9.788 byte** (a regime: 48,5 kB liberi, blocco 34,8 kB). Qualcosa lo ha fatto scendere: ora c'è la riga `[RAM] il minimo è sceso…` con l'ultima richiesta web.
- Il router assegna l'indirizzo a ogni avvio: **consigliata la prenotazione nel router**.
- Password della pagina: utente `volora`, password generata la prima volta (compare nel log dell'avvio).
- Cosa chiedere all'autore: il log dall'avvio con le righe `[web]`, `[RAM]`, `[wifi]`, `[misura] ciclo`.

## 4. Punti aperti
- **Studio «in decantazione» (18/12/2026): canale comune a R10, frequenze di lavoro diverse, voting e roaming** → `docs/canale-comune-r10-v3.md` (solo studio, nessun codice; decisioni aperte al §9). **L'autore lo ha messo da parte per ora: non riprenderlo senza che lo chieda.**
- **Prove su schede** delle cose «da provare» della tabella; due foto di fila; diario della posizione a schermo spento (5-10 minuti).
- **Gradini FSK:** negli invii lunghi i gradini R0-R2 si disallineavano; corretta la perdita del MODE-ACK, resta da vedere se basta.
- **Studi senza codice:** LoRa APRS ogni 10 minuti con spunta (`posizione-r10-v3.md` §8), MeshCom nel V3 (`docs/meshcom-v3.md`), copertura dei nodi in tre strati (`docs/copertura-nodi-v3.md`, mockup `docs/mockup-copertura-v3.html`).
- **Posizione automatica:** manca l'uscita a R10 in modo Voce, il raccoglimento sul nodo e l'invio al reflector con RSSI e SNR.
- **OTA:** feedback alla mobile per il comando radio AGGIORNA (§13), ripresa del download, avviso OLED.
- **Pulizia:** ridurre le righe `[nodo] DATI` a fine sperimentazione; commenti con «voce V2»; pagina «Installa e configura» da semplificare.
- **App:** correggere la causa del GPS a schermo spento dopo aver letto il diario (wake lock, batteria, tipo `connectedDevice`, invio dal lato nativo).

## 5. CI
- Dal 18/12/2026: **solo l'ultimo push per ramo** (le esecuzioni vecchie si annullano), **i firmware si compilano subito** senza aspettare le prove, la pubblicazione aspetta anche le prove, **i commit di soli documenti non fanno partire niente** (restano dentro `docs/pdf/**` e `docs/modi-radio-v3.md`).
- Le prove sul PC sono divise in 4 job in parallelo (`prove-sim`, `prove-fw`, `prove-rete`, `prove-app`), stessi 63 passi di prima. Durata nuova: da misurare sul primo run.
- Le prove che leggono i documenti girano solo con un push che tocca codice.

## 6. Comandi utili
- Prove sul PC del firmware V3: `make -C firmware/v3 test` (circa 4 minuti; lanciare in background e leggere solo gli errori: `| grep -E " error |[1-9][0-9]* falliti|FALLIT"`).
- Pagina del nodo: `python3 tools/gen_nodo_page.py` (rigenera `nodo_page.h` e `archivio_page.h`), poi `node tests/page/run_nodo_rete.js`.
- Riferimento Python del protocollo: `tools/img_proto.py`; conformità C++ con `firmware/v3/build/tracce` (la rigenera il Makefile); golden del simulatore con `python3 tools/golden_sim_immagini.py scrivi` solo per cambi voluti.
- Seriale del nodo/mobile: l'autore la legge da un PC con AnyDesk; chiedere sempre le righe che contano, non il log intero.


## 19/12/2026 - Voce diretta: handshake a turni (da provare su schede)
- Log dell'autore: due mobili a 1 m, nessun QSO. Cause: CONFIRM del chiamante e REPLY del rispondente si sovrapponevano (half-duplex, entrambi a R10); il chiamante si dichiarava collegato e passava a R5 subito, il rispondente scadeva a R10.
- Corretto in `firmware/v3/src/voice_direct.h`: CALL -> REPLY (ogni 4 s, scade a 14 s) -> CONFIRM (solo dopo aver sentito la REPLY, +0,3 s) -> ACK (nuovo `kSessAck`=6, 3 volte ogni 1,6 s). Il chiamante e' collegato e passa al gradino del modo SOLO dopo l'ACK; il rispondente passa dopo l'ultimo ACK. Senza chiusura entro 14 s tutte e due restano a R10.
- Provato SOLO sul PC (`make -C firmware/v3 test`, `tests/test_voice_direct.cpp`: niente sovrapposizioni, perdite 30-40%). Su schede: NON provato. Rischio noto: se tutti e tre gli ACK vanno persi il rispondente resta collegato a R5 da solo (il chiamante scade a R10).
- Prima di dire «fatto»: servono i log di due mobili con firmware nuovo (CI) a 1 m.

## 19/12/2026 - Voce diretta: suoni della sessione (da provare su schede)
- Prova su schede dell'handshake a turni (log 16:17): entrambe COLLEGATI e a R5 (provato dall'autore). Il primo START era andato perso perche' non si capiva quando si poteva parlare.
- Suoni, allineati a quelli esistenti (`voice_direct_board.h`, `sessionCues`): CALL partita = roger 1000 Hz 50 ms; mi chiamano = i primi due bip della sveglia (500, 700 Hz); collegato e radio gia' sul gradino del modo = i 3 bip crescenti della sveglia; nessuna risposta o handshake non chiuso = bip grave 1000 Hz 400 ms; l'altra esce = due bip discendenti.
- ACK ridotti a 2 (il rispondente e' pronto prima). Non provato su schede: serve il log e il parere dell'autore sui toni.
- 19/12/2026 (dopo la CI verde): l'autore ha caricato il firmware con handshake a turni e suoni su due mobili e dichiara che **i suoni funzionano a dovere** e il QSO diretto a 1 m funziona (dichiarazione sua, senza log: non si sa i dettagli di durata, PTT di entrambe, ricezione a distanza).

## 19/12/2026 - Nodi: posizioni dalle chiamate della voce diretta (da provare su schede)
- Il nodo a riposo a R10 tratta CQ, CALL, REPLY, CONFIRM e ACK della voce diretta (frame 14/14, nominativo + posizione del mittente) come un BEACON di posizione: stessa coda, stesso invio al reflector (frame 83), stesse tracce e coperture in mappa. L'ESCI non conta. Codice: `Station::onSessionFrame` in `firmware/v3/src/medium.h`; prova da Station nuova in `tests/test_node_radio.cpp` (`restSessionFrames`).
- Limiti: si vedono solo le chiamate a R10 (non la voce a R5, non la durata del QSO). NON provato su schede: serve il log del nodo con due mobili in chiamata a portata di R10.
- Da decidere con l'autore: mostrare in mappa anche il collegamento «A <-> B» (linea o etichetta con orario)? Servirebbe un frame nuovo nodo -> reflector.
- 19/12/2026 **Linea «A <-> B» in mappa (da provare su schede e su Prime):** nodo -> reflector con `REFL_COLLEGAMENTO` (frame 84, 18 byte: `refl_client.h`, `Station::onSessionFrame`, `pos_uplink.h` `pumpLinks`, `node_net.h`); reflector `reflector/collegamenti.patch` (`tools/link_store.h`, `links` in `/status.json`, coppia tenuta 15 min, max 20); mappa `reflector/mappa_pubblica.html` (linea tratteggiata blu fra le ultime posizioni note, etichetta con eta'). Il nodo manda UN collegamento per coppia ogni 30 s al massimo, da CONFIRM o ACK sentiti a R10. Provato SOLO sul PC (`make -C firmware/v3 test`, `reflector/build.sh`, `node tests/page/run_collegamenti.js`). Per vederlo servono: firmware nuovo sul nodo, **reflector nuovo su Prime** (build + restart di `vlreflector`) e due mobili che si chiamano a portata R10 del nodo. Limite: si vede il momento del collegamento, non la durata del QSO a R5 (la coppia sparisce dopo 15 minuti).
- 19/12/2026 sera: **linea «A <-> B» PROVATA dall'autore su Prime e schede** (screenshot della mappa: linea tratteggiata blu fra IU5HJU e IZ5FSN con l'etichetta «IU5HJU <-> IZ5FSN voce diretta»; reflector aggiornato con `~/aggiorna-reflector-v3.sh`, `links` presente in `/status.json`). Senza log del nodo. Le due mobili risultano a circa 2 km una dall'altra pur essendo vicine: le posizioni sono quelle salvate/ricevute nelle mobili (non indagato).

## 20/12/2026 - T-Beam: GPS di bordo acceso di base (da provare su schede)
- Segnalazione: il T-Beam di IU5SEK non trasmette la posizione GPS; in mappa sembrava arrivare solo il locatore. Cause nel codice: `gps.begin(prefs.getBool("gps", false))` (GPS di bordo SPENTO di base, come la v2): senza `GPS ON` la posizione del BEACON veniva dal telefono (se collegato, ultima posizione ricevuta) o dal locatore fisso; senza telefono ne' locatore nessun BEACON.
- Corretto in `main_mobile.cpp`: GPS di bordo ACCESO di base sul T-Beam (`GPS OFF` lo spegne e si ricorda; sulla T3 non cambia niente). Con un fix la posizione del BEACON e' sempre quella del GPS di bordo (gia' cosi': `LiveBridge::setGps` vince sul telefono). Il log del BEACON dice ora **da dove** viene la posizione: `GPS di bordo`, `telefono (... GPS di bordo SPENTO: GPS ON / acceso, senza fix)`, `locatore fisso ...`.
- **Non provato su schede.** Chi ha gia' salvato `GPS OFF` resta spento: serve `GPS ON` (comando seriale, o il pulsante GPS dell'app). Il primo fix puo' richiedere alcuni minuti a cielo aperto.
- Aperto (non cambiato): scollegando il telefono la sua ultima posizione resta in uso come posizione attuale; con il GPS di bordo senza fix e il telefono scollegato un mezzo in movimento manderebbe una posizione vecchia. Proposta: far scadere la posizione del telefono dopo alcuni minuti senza aggiornamenti. Da decidere con l'autore.
- 20/12/2026 (seconda verifica, a richiesta dell'autore) **BEACON di posizione del T-Beam: cosa e' verificato e cosa no.**
  - Letto nel codice, **verificato**: `feedGps` gira in ogni modo (sta in cima a `updateDisplay`, prima di qualunque uscita anticipata); con un fix `LiveBridge::setGps` vince sul telefono; il passaggio locatore -> GPS fa partire un nuovo BEACON dopo 60 s senza aspettare i 10 minuti (nuova prova in `tests/test_pos_beacon.cpp`); il PMU e' l'AXP2101 con il GPS su ALDO3, come il codice LILYGO per il T-Beam V1.2.
  - **Non verificato**: `gps_board.h` dice «STUDIO: mai provato su una scheda»; il pin PPS (GPIO37) e' «DA CONFERMARE». Nessun log del GPS del T-Beam di IU5SEK: non si sa se abbia mai preso un fix. Dal registro dell'app (ora dalla posizione del telefono, 43.73167 10.91835) la posizione in mappa e' quella del telefono, **non** il centro del locatore (3,5 km piu' a est): quindi in quel momento non c'era il GPS di bordo.
  - Corretto: GPS di bordo acceso di base; il registro della scheda (app) dice ora «GPS di bordo acceso», «FIX lat, lon, N satelliti», «fix perso», «nessun fix, N satelliti, M frasi» (o «nessun dato dalla seriale», se manca l'alimentazione); il log del BEACON dice da dove viene la posizione; **la posizione del telefono scade 5 minuti dopo lo scollegamento** (collegato non scade; prova in `tests/test_live.cpp`).
  - Per chiudere serve il registro della scheda di un T-Beam a cielo aperto, 5-10 minuti, **con il telefono scollegato**: le righe `GPS di bordo ...` e `posizione automatica inviata`.
- 21/12/2026 **GPS del T-Beam senza fix (log dell'autore, 10:10-10:14: «satelliti 0, frasi lette 0, errori 0»).** Confronto V2 / V3 (letto): pin (RX 34, TX 12), 9600 baud, buffer 2048, ALDO3 3,3 V, ordine PMU -> GPS e parser NMEA sono **equivalenti**; il V3 in piu' attiva l'interrupt PPS sul GPIO37 e accende il GPS piu' tardi nel `setup()`. Quel log dice che **i caratteri arrivano** (altrimenti la scheda scriverebbe «nessun dato dalla seriale») **ma nessuna frase ha il checksum giusto e non c'e' nemmeno un errore di checksum**: tipico di una velocita' sbagliata (rumore senza «$»...) o di una linea quasi ferma. Non si puo' dire di piu' senza i byte.
  - **Trovata la causa probabile (21/12/2026, confronto con il repository V2 aggiornato):** lo stesso identico sintomo («satelliti 0, frasi lette 0, errori 0») era gia' stato risolto nella v2 il 25/11/2026 sul **T-Beam 1262 di IK5PWR (NEO-M8N)** con `lib/voicecore/gps_probe.*` (`docs/tbeam-sx1262.md` della v2): se arrivano byte ma nessuna frase valida, il modulo e' a un'altra velocita' o configurato per parlare **solo in UBX** (binario, per esempio dopo un altro firmware): la scheda lo riconosce (`B5 62`), gli chiede **in RAM** di mandare anche NMEA (UBX-CFG-PRT) oppure prova 38400, 115200, 57600, 19200, 4800 baud. Il V3 aveva portato il `gps.cpp` della v2 **prima** di quella correzione. Verificato sul campo dall'operatore nella v2 (riferito).
  - **Portato nel V3** (`src/gps_probe.h`, header-only, copia della v2; `src/gps_board.h` `probeStep`; prova `tests/test_gps_probe.cpp`, 13 controlli, come la v2): ogni 6 s scrive cosa arriva (byte, `$`, UBX si/no, primi byte in esadecimale), invia UBX-CFG-PRT o cambia velocita', e a ogni tentativo lo dice nel log e (ogni minuto) nel registro dell'app. **Non provato su schede.** Il codice di `gps_board.h` e' stato compilato (solo sintassi) con una seriale finta; `main_mobile.cpp` si compila in CI.
  - **Applicabilita' al T-Beam 1262 di IK5PWR:** e' il caso per cui la v2 ha fatto questa correzione; con il firmware V3 nuovo vale lo stesso (stessa scheda, stessi pin, stesso NEO-M8N): da verificare sulla sua scheda con il registro `[gps]`.
- 21/12/2026 **CORREZIONE a quanto scritto sopra (errore mio):** il T-Beam 1278 dell'autore ha un **u-blox NEO-6M** (generazione 6, solo GPS, NMEA `$GP...`; `docs/pinout.md` e `tools/render_wiring.py` della v2) e **non** lo stesso modulo di IK5PWR, che sul T-Beam 1262 ha un **NEO-M8N** multi-costellazione (`$GN...`, capace di UBX; `docs/tbeam-sx1262.md` della v2). La frase «il resto e' uguale» di quel documento riguarda pin e PMU, non il modulo GPS. Conseguenze:
  - La diagnosi UBX portata dalla v2 (`gps_probe`) nasce per l'**M8N** di IK5PWR: per il NEO-6M il caso «solo UBX» e' improbabile (di fabbrica parla NMEA a 9600). Resta utile come diagnosi (byte in chiaro) e per la ricerca della velocita'; per IK5PWR e' proprio il caso previsto.
  - La v2 sul **suo** T-Beam 1278 con NEO-6M **funzionava** (fix a 4 satelliti, 4-10 novembre): quindi il modulo e i pin vanno. Le differenze V2 -> V3 viste nel codice sono due: il V3 attiva l'interrupt **PPS sul GPIO37** (pin «da confermare sullo schema», la v2 non lo aveva) e accende il GPS piu' tardi nel `setup()`. **Ipotesi (non provata):** un GPIO37 non collegato con interrupt sul fronte puo' scattare di continuo e togliere tempo alla CPU. Per eliminarla l'interrupt PPS ora si aggancia **solo dopo la prima frase NMEA valida**.
  - Resta da guardare nel registro il dump dei primi byte: dira' se il NEO-6M manda `24 47 50 ...` (`$GP`), rumore o niente.
- 21/12/2026 10:57 **GPS del T-Beam 1278 (NEO-6M): FIX PROVATO dall'autore con il firmware `b276c6f`** (log: `[gps] fix 43.79415, 11.09508, 10-12 satelliti`). **La causa precisa NON e' stabilita**: con lo stesso firmware cambiano tre cose rispetto al log senza fix (PPS agganciato solo a frasi valide, dump dei primi byte/ricerca della velocita' presenti ma non necessari se la velocita' era giusta, e l'autore era probabilmente all'aperto). Servono le righe del log da prima del fix (`[gps] acceso`, eventuali `arrivano byte...`, `provo N baud`, `frasi valide: aggancio il PPS`) per sapere quale. Da fare ancora: verificare che il BEACON dica `posizione da: GPS di bordo` e che in mappa compaia la posizione GPS (non il locatore).
- 21/12/2026 10:58 **BEACON con la posizione del GPS di bordo: PROVATO dall'autore** (log: `[posizione] BEACON di posizione inviato a R10 (15 byte, fermo, in voce standard) posizione da: GPS di bordo`, preceduto da `[gps] fix ... 12 satelliti`). Il T-Beam 1278 manda quindi il GPS senza dipendere dal telefono. Da vedere ancora: il punto in mappa (43.794, 11.095) e il registro dell'app; manca ancora il log di PRIMA del fix per attribuire la causa (PPS, velocita' o cielo aperto). Da provare sul T-Beam 1262 di IK5PWR (NEO-M8N) con lo stesso firmware.
- 21/12/2026 **Punto in mappa con la posizione GPS di bordo: CONFERMATO dall'autore** (T-Beam 1278, firmware `b276c6f`, telefono scollegato): GPS -> BEACON a R10 -> nodo -> reflector -> mappa, provato su schede. Aperto: causa precisa dell'ex mancato fix; prova sul T-Beam 1262 di IK5PWR (NEO-M8N).
- 21/12/2026 **Mappa pubblica: tempi in ore, minuti e secondi** (richiesta dell'autore): «ultima posizione 100 s fa» -> «1 min 40 s fa», «74067 s fa» -> «20 h 34 min 27 s fa» (`agoText` in `reflector/mappa_pubblica.html`, ultime trasmissioni e scheda della stazione). I secondi tecnici si vedono aprendo la mappa con **`?debug`** nell'indirizzo (`/mappa?debug`): accanto al tempo compare «(100 s)». Prova di pagina in `tests/page/run_collegamenti.js`. La mappa e' dentro il binario del reflector: per vederla sul sito serve il **reflector nuovo su Prime** (`~/aggiorna-reflector-v3.sh`, dopo la CI verde). Non provata su Prime.
