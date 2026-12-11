# Il reflector V3

> **Stato (26/11/2026): progetto scritto, con un riferimento in Python provato sul PC e contro il VERO `vlnode` della v2.** Non c'è ancora un reflector di produzione né un gateway V3 sulle schede; l'interoperabilità è provata con il programma `vlnode` della v2 su veri socket UDP, **non con schede**.

**Decisione dell'autore (26/11/2026):** il reflector V3 **sostituirà il reflector v2**. Poiché l'infrastruttura v2 non si modifica ([compatibilita-v2.md](compatibilita-v2.md)), il nuovo reflector è un **sostituto compatibile**: i nodi v2 già installati continuano a collegarsi **senza cambiare nulla** (stesso indirizzo, stessa porta, stesso id, stessa chiave); i nodi V3 ottengono in più il trasporto del V3.

## 1. Cosa ho letto e cosa ho provato
- **Letto** nel codice v2: `lib/voicecore/node_link.*` (il collegamento VoLoRa-IP), `reflector_core.*` (regole di inoltro), `docs/reflector.md`, `docs/studio-nodo-internet.md` (documenti del submodule, non modificati).
- **Scritto** in [`tools/nodelink.py`](../tools/nodelink.py) un porting del collegamento e in [`tools/reflector_v3.py`](../tools/reflector_v3.py) il reflector (logica e un piccolo server UDP).
- **Provato** in due modi: (1) `tests/sim/test_reflector_v3.py`: logica con client finti (23 verifiche: collegamento, inoltro, arbitraggio della voce, firma, ripetizione, estensione V3); (2) **`tests/interop/test_reflector_vs_vlnode.py`: due `vlnode` veri della v2** (compilati dal submodule) si collegano al reflector V3 su socket UDP veri, il testo e la voce di uno arrivano all'altro con il flag `RELAYED` e **nessuna firma viene rifiutata**.

## 2. Il collegamento (identico alla v2)
Datagramma UDP: `'V' 'L' | versione (1, = 1) | tipo (1) | canale (1) | id nodo (4) | id di avvio (4) | contatore (4) | lunghezza (1) | contenuto | firma (8)`, firma = **HMAC-SHA256 troncato a 8 byte** con la chiave di 16 byte del client, su tutto ciò che precede. Tipi: 1 HELLO, 2 CHALLENGE (sfida), 3 RESPONSE, 4 PACKET (un pacchetto radio così com'è), 5 KEEPALIVE. Il collegamento è **attivo solo dopo l'autenticazione a vicenda** (sfida dopo un riavvio); HELLO ogni 2 s finché non è attivo, KEEPALIVE ogni 20 s, caduto dopo 60 s. **I client scrivono per primi**: nessuna porta aperta sul loro router. **Non cambia un bit.**

## 3. Comportamento per la v2 (identico)
- Un solo **modo voce** per reflector (1 Range o 4 Standard), il **testo** (modo 7) passa sempre, gli altri modi si scartano.
- **Chi parla per primo tiene il canale** fino al pacchetto di fine (`END`) o a 3 s senza pacchetti; la voce degli altri nel frattempo si scarta (e si conta). La parità passa solo se il canale è libero o è di chi parla.
- **Ogni pacchetto inoltrato ha il flag `RELAYED`**, mai al mittente. Con due gateway che ricevono la stessa mobile (isofrequenza) vale lo stesso arbitraggio: il secondo viene scartato.
- **Un id sconosciuto si ignora senza rispondere** (nessuna amplificazione); firma sbagliata e contatore vecchio si scartano.
- **File dei client**: `id  chiave(32 cifre esadecimali)  nominativo [nome]`, uguale alla v2: **nessuna riga cambia**.

## 4. L'estensione V3
Un client V3 si **dichiara** nei suoi HELLO e KEEPALIVE, dopo i 9 byte di stato della v2 (5 di stato + 4 dell'indirizzo pubblico, a zero se ignoto): `'V' '3'`, **revisione** (1), **capacità** (1: bit 0 vuole i frame V3, bit 1 manda l'annuncio della rubrica). I client v2 e il reflector v2 leggono solo i primi 9 byte, quindi **l'estensione non disturba** (provato con i `vlnode` veri). Il reflector risponde con la stessa estensione **solo ai client che l'hanno dichiarata**.

**Regola d'oro: un client v2 non vede mai un frame V3 e non può inserirne.** Il frame V3 ha il byte 0 `0x3X` (versione 3 nel nibble alto): lo scartano i decodificatori v2, ma il reflector non lo manda comunque.

**Cosa trasporta il V3** (e cosa no). Le **beacon, i POLL e le identificazioni dei nodi restano locali** (radio): su Internet non servono e consumerebbero banda. Su Internet viaggiano gli **oggetti** (immagini, file) fra stazioni che non si sentono in radio:
| Frame (sottotipi del frame 14, [mesh-v3.md](mesh-v3.md)) | Verso | Contenuto |
|---|---|---|
| `REFL_ANNUNCIO` (80) | gateway → reflector | quali stazioni il gateway **sente** nella sua zona radio: fino a 20 voci `(nominativo, età in secondi)`, ogni minuto circa |
| `REFL_INOLTRO` (81) | gateway → reflector → gateway | **busta**: nominativo di destinazione, di origine, ttl e **dentro il frame V3** (OFFER, DATA, STATUS, DONE…) |
| `REFL_ESITO` (82) | reflector → gateway | `consegnato`, `non trovato` o `rifiutato` (ttl esaurito) |

**Instradamento.** Il reflector tiene una **rubrica**: per ogni gateway V3 le stazioni dell'ultimo annuncio, con scadenza di **10 minuti**. Una busta va al gateway che ha sentito la destinazione **più recentemente** (mai al mittente), con il `ttl` ridotto di uno, e il mittente riceve l'esito. Il gateway di destinazione trasmette il frame in radio nella sua zona con le regole V3 (una stazione che non sente più la destinazione risponde con il suo STATUS, e la sessione prosegue).

## 5. Perché è un sostituto, non un'aggiunta
- **Lo stesso programma, lo stesso file, la stessa porta.** Sul server si ferma il vecchio e si avvia il nuovo con lo **stesso file dei client**: i nodi v2 si ricollegano da soli (dopo il riavvio la sfida li fa rientrare). **Ritorno indietro** semplice: si riavvia il vecchio con lo stesso file.
- **Prima in parallelo:** si avvia il nuovo su **un'altra porta** con un file di prova, si collegano un nodo v2 e uno V3, e solo dopo si sostituisce.
- **Il V3 è un di più:** se il reflector V3 non c'è (Internet giù), i gateway V3 ripiegano sulla **rete mesh** ([configurazione-nodo.md](configurazione-nodo.md)).

## 6. Sicurezza
Una chiave **per client** (si può togliere un client senza toccare gli altri); firma su ogni datagramma; contatore anti-ripetizione; sfida dopo un riavvio; **nessuna risposta a chi non è in elenco**. I frame V3 sono accettati **solo** dai client che li hanno dichiarati e **solo** quelli del reflector (annuncio e busta): gli altri frame V3 si scartano. Il contenuto **non è cifrato** (come la radio: la firma impedisce di inserire pacchetti, non di leggerli). La chiave SYSOP dei comandi via radio è un'altra cosa.

## 7. Valutazione del reflector C++ della v2 (26/11/2026)
**Domanda:** estendere il C++ della v2 (stessa installazione, stesse pagine web) o tenere Python?

**Com'è fatto** (letto e compilato in una copia, il submodule non si tocca):
| Parte | File | Righe |
|---|---|---|
| Collegamento VoLoRa-IP | `node_link.h/.cpp` | 143 + 194 |
| Logica del reflector (senza socket né orologio) | `reflector_core.h/.cpp` | 144 + 280 |
| File dei client, password, HTTP | `reflector_config`, `admin_auth`, `http_mini`, `sha256` | circa 600 |
| Server UDP e pagine web | `tools/vlreflector.cpp`, `vlreflector_page.h`, `vlreflector_public.h` | 735 + 212 + 96 |
| Prove | `test_reflector_core` (79 controlli), `test_node_link` (67), `test_reflector_config`, `reflector_smoke.sh` | 480 + 301 + 78 + 138 |

- **Provato qui:** i test del reflector e del collegamento **passano con ASan e UBSan** (79 e 67 controlli, 0 falliti); il reflector si compila **senza avvisi** (`-Wall -Wextra`) con **soli 8 file** di `lib/voicecore` (`admin_auth`, `http_mini`, `packet`, `position`, `reflector_config`, `reflector_core`, `node_link`, `sha256`) più il server: binario da circa 200 kB, nessuna dipendenza dalla parte audio/radio.
- **Struttura buona per estenderla:** la logica (`ReflectorCore`) è separata dai socket (`IReflectorNet`) e il server la usa solo con la sua interfaccia pubblica (client, statistiche, chi parla): **le pagine web non vanno toccate** per far funzionare il V3.

**Dove si tocca** (solo due moduli):
1. **`NodeLink`** (circa 25 righe): il payload di stato di HELLO e KEEPALIVE è un buffer fisso da 9 byte (`uint8_t p[9]`): va reso più lungo per l'estensione e va letto quanto c'è oltre i 9 byte (oggi si ignora). La lettura dei primi 9 byte non cambia: è quello che ho provato con i `vlnode` veri.
2. **`ReflectorCore`** (circa 200 righe): campi in più per client (dichiarazione V3, rubrica delle stazioni sentite con scadenza), un ramo **prima** di `decodePacket` (che scarta ogni pacchetto con versione diversa da 2 e conterebbe i frame V3 come "non validi"), i due frame `REFL_ANNUNCIO` e `REFL_INOLTRO` e l'esito, nuovi contatori. Le destinazioni si confrontano sui **6 byte** del nominativo compatto, senza portare in C++ la tabella dei 6 bit.
3. **Facoltativo:** una colonna "V3" e la rubrica nella pagina di amministrazione (`vlreflector_page.h`).

**Il modo di tenerlo: una patch sopra la v2, non una copia.** Il reflector V3 si costruisce **applicando una patch (circa 300 righe) ai file della v2 del submodule** in una cartella di compilazione: il submodule resta intatto, la modifica è piccola e rivedibile, e **se la v2 cambia la patch non si applica e la CI lo dice**. Si evita la copia che col tempo si scosta dall'originale.

**Confronto**
| | C++ con patch sulla v2 | Python (il riferimento di oggi) |
|---|---|---|
| Pagine web, password, ricarica con SIGHUP, systemd | **già pronte e provate** | da riscrivere (circa 1300 righe) |
| Prove | si riusano le 146 verifiche e lo smoke test | solo le mie 23 e l'interoperabilità |
| Sostituzione del servizio | stesso nome, opzioni, file, servizio systemd | comando diverso |
| Lavoro | patch di circa 300 righe e prove (circa 150 righe) | nessuno ora, ma molto per arrivare alle stesse funzioni |
| Rischio | patch da tenere allineata alla v2 (la v2 è ferma al tag `v0.1.0-rc.1`) | meno collaudato |
| Velocità, memoria | più che sufficienti per UDP a pochi pacchetti al secondo | idem |

**Raccomandazione:** **C++ con patch sulla v2**, e tenere il Python come **riferimento di prova** (oracolo) per confrontare il comportamento nei test. È la strada con il minor rischio di rompere la compatibilità, perché riusa tutto ciò che è già provato e tocca solo i due moduli necessari.

## 8. Non fatto, e da decidere
- **Server di produzione:** deciso il C++ con patch sulla v2 (punto 7); la patch è scritta e provata sul PC (punto 9). Il Python resta riferimento di prova. Manca una prova su un server vero con nodi veri.
- **Pagine di amministrazione e pubblica** (chi è collegato, chi parla): non portate; vanno uguali alla v2, con in più una colonna "V3" e la rubrica. Quella pubblica non mostra indirizzi, chiavi, id.
- ~~**Limiti di velocità** per client e di dimensione dei trasferimenti V3~~ **Deciso e scritto il 26/11/2026** (punto 10), valori di partenza da fissare con le prove.
- **Più modi voce insieme** (oggi un reflector inoltra un solo modo voce: limite della v2 tenuto per compatibilità).
- ~~**Stanze**~~ **Deciso il 26/11/2026: non ora.** Si resta con il canale 0, come la v2.
- **Collegamento con reflector esterni** (SvxLink, YSF, DMR): resta quello che dice lo studio della v2.
- **Prova su schede:** nessun gateway V3 esiste ancora; il lato "client V3" è solo nelle prove.

## 9. La patch C++ (26/11/2026)
- **Dove:** `reflector/v3.patch` (diff unificato, `patch -p1`) su sei file della v2: `node_link.h/.cpp`, `reflector_core.h/.cpp`, `tools/vlreflector.cpp` e `tools/vlreflector_page.h`. Il submodule non si tocca: `reflector/build.sh <cartella>` copia i file della v2, applica la patch e compila `vlreflector` (stesse opzioni del v2) più le prove, con `-Wall -Wextra`, ASan e UBSan. Se la v2 cambia quei file, `patch` fallisce e la CI lo segnala.
- **Cosa aggiunge:** estensione di stato nel NodeLink (`setStatusExtension`, `peerExtension`: i byte dopo i 9 di stato in HELLO e KEEPALIVE, che i client v2 ignorano); nel `ReflectorCore` la dichiarazione V3 del client, la rubrica con scadenza di 10 minuti (6 byte grezzi del nominativo, massimo 20 voci per annuncio), `REFL_ANNUNCIO` / `REFL_INOLTRO` (ttl ridotto di uno) / `REFL_ESITO` e i contatori `v3Forwarded`, `v3Refused`, `v3Announces`. Un client che non ha dichiarato V3 non può iscrivere né ricevere frame V3 (contati come rifiutati, non come pacchetti v2 rovinati).
- **Pagina di amministrazione:** nella tabella dei nodi c'è la colonna **V3** ("sì" se il nodo ha dichiarato il V3), lo stato JSON porta `v3` per nodo e i contatori `v3Announces`, `v3Forwarded`, `v3Refused`; la riga di fine servizio li riporta. La pagina pubblica non cambia.
- **Provato sul PC:** le prove della v2 sui moduli patchati restano identiche (79 e 67 controlli); 26 controlli nuovi in `reflector/tests/test_reflector_v3.cpp`; `tests/interop/test_reflector_cpp.py` con due veri `vlnode` v2 (testo, voce RELAYED, nessuna firma errata) e client V3 su socket UDP veri (annuncio, busta, esito consegnato e non trovato, client v2 escluso).
- **Nota:** il reflector comunica la sua dichiarazione V3 nel KEEPALIVE successivo (fino a 20 s); i frame V3 non la aspettano, perché il reflector riconosce già il client dal suo HELLO.
- **Non provato:** nessuna scheda vera; nessun server in esercizio; la colonna V3 è provata sullo stato JSON e sul testo della pagina, non in un browser.

## 10. Limiti per client V3 (26/11/2026)
Scritti nella patch C++ (`reflector/v3.patch`) e nel riferimento in Python (`tools/reflector_v3.py`), con gli **stessi valori**. Provati sul PC; **i valori sono di partenza**, da fissare con le prove su un server vero.

| Limite | Valore di partenza | Cosa succede oltre |
|---|---|---|
| Buste (`REFL_INOLTRO`) per client | **1200 al minuto** (20 al secondo: sopra il massimo della radio, un frame da 255 byte a R3 dura 58 ms) | la busta non viene inoltrata; il mittente riceve `REFL_ESITO` **RIFIUTATO** |
| Annunci della rubrica per client | **12 al minuto** (uno ogni 5 s) | l'annuncio è scartato, la rubrica resta quella di prima |
| Byte inoltrati per client | **256 kB ogni 10 minuti** (rete di sicurezza se manca l'OFFER) | come le buste: RIFIUTATO |
| Oggetto dentro la busta | **64 kB**, come la radio e il ponte telefono-scheda | un frame OFFER del protocollo immagini con dimensione maggiore è rifiutato (**RIFIUTATO**) |

I conteggi sono **per client** e a **finestra fissa** (un minuto per le buste e gli annunci, 10 minuti per i byte): chi supera il limite non influenza gli altri. Cambiare la chiave di un client azzera i suoi contatori. Lo stato JSON della pagina di amministrazione e la riga di fine servizio riportano `v3RateLimited` e `v3TooBig`.

**Limite del controllo del tetto:** il reflector legge solo il frame OFFER (dimensione a 24 bit); un oggetto che dichiara una dimensione piccola e poi manda più pezzi del dichiarato non è fermato dal tetto per oggetto, ma dal tetto di byte per client. Il controllo completo, che ricorda la dimensione di ogni oggetto, non è scritto.

## 11. Richieste di cambio modo in voce attraverso nodi e reflector (05/12/2026)

**Domanda:** il messaggio con cui due stazioni in modo Voce si accordano per passare ai dati V3 o alla voce diretta ([voce-v2-nel-v3.md](voce-v2-nel-v3.md), §6i e §6j) si propaga in rete senza problemi? Arriva solo al destinatario o a tutti?

**Risposta (letto il codice del reflector della v2 e provato):**
- Il messaggio è un **testo V2 normale** (`V3 IU5HJU>IK5PWR IMG 38KB`, risposta `V3 IK5PWR>IU5HJU SI`, CQ `V3 IU5HJU>CQ DIR 433.600 20S`; al massimo 64 caratteri, ASCII stampabile senza graffe: validi per `isValidText` della v2, che ammette 150). Il **modo testo (7) passa sempre** nel reflector, anche mentre qualcuno parla, con il flag RELAYED e mai a chi l'ha mandato (`reflector_core.cpp`).
- **Non può arrivare «solo al destinatario»**: il testo v2 non ha un destinatario, il reflector lo manda a **tutti gli altri client** e i nodi lo ripetono sulla radio. È un **broadcast**, sia per la richiesta a un nominativo sia per il CQ. **Chi non è nominato lo ignora** (`Responder::onMsg` guarda il nominativo; il CQ lo ricevono tutti). Una scheda v2 senza V3 lo mostra come un normale testo.
- Un instradamento al **solo destinatario** esiste solo per i frame V3 (`REFL_INOLTRO`, punto 4) fra **gateway V3**, che non servono a chi parla con una scheda in modo Voce attraverso un nodo v2: quella scheda non vede frame V3. Quindi per questa funzione **non si modifica nulla nella patch del reflector**: è già allineata, perché il messaggio è un testo v2.
- **Provato sul PC:** `tests/sim/test_reflector_v3.py` (7 messaggi: richieste, SÌ, NO, CQ, diretta e voce V3: arrivano uguali a tutti gli altri client, con RELAYED, mai al mittente) e `tests/interop/test_reflector_cpp.py` (un vero `vlnode` v2 riceve intatti quattro di questi testi dal reflector C++ con la patch). **Non provato:** nodi, reflector e schede veri; la latenza di rete (la richiesta aspetta 20 s) e il ritardo dei nodi se il canale è occupato (il mittente riprova per 10 s).
- **Dopo il SÌ:** i dati V3 viaggiano fra i due mobili **via radio** (stesso canale dati) o, se non si sentono, fra **gateway V3** con `REFL_INOLTRO` (punto 4): nessun gateway V3 esiste ancora, quindi per ora l'accordo in voce attraverso i nodi funziona solo se i due mobili sono poi **a portata radio uno dell'altro**.

## 12. Ponte della voce fra nodi v2 e nodi V3 (09/12/2026)
**Decisione dell'autore:** il reflector V3 fa da **traduttore** della voce, così un nodo v2 e un nodo V3 si sentono attraverso Internet. La v2 non si modifica; la voce V2 resta abbandonata nel firmware V3 (nessuna compatibilità in aria): la traduzione sta **solo nel reflector**.

**Perché si può senza ricodificare.** Il modo 4 della v2 (Codec2 3200: 12 frame da 16 byte = **192 byte** per pacchetto) e il frame VOCE 14/13 della voce standard V3 (modo 0) portano **gli stessi 192 byte di audio**: cambia solo l'intestazione. Codice: `tools/voce_ponte.py` (traduzione) e `tools/reflector_v3.py` (canale e inoltro).

**Regole (riferimento Python, `tests/sim/test_voce_ponte.py`):**
- **Capacità `CAP_VOICE` (bit 2 della capacità V3 negli HELLO/KEEPALIVE).** Il ponte si offre **solo** ai client V3 che la dichiarano e solo se il reflector è in modo voce 4 (con il modo 1, Codec2 1200, il ponte è spento). Un client V3 senza la capacità si comporta come prima: riceve i pacchetti v2 e non può inserire voce V3 (rifiutata e contata).
- **v2 → V3:** lo START della v2 (nominativo e posizione, senza audio) si ricorda e va nel primo frame V3 (seq 0) con l'audio; START con nominativo e posizione **ogni 10 pacchetti**, come la voce standard; la **parità XOR si scarta**; END diventa il flag «ultimo»; **RELAYED** (bit 5) sempre acceso, perché la copia in aria del nodo non venga ripetuta da altri ripetitori. Un nodo v2 con la **posizione spenta** (di base nella v2) manda nominativo senza posizione: il frame V3 la vuole sempre, e si mette il **segnaposto `AA00aa`** (angolo del reticolo, non un luogo vero): il firmware V3 lo riconosce (`isNoPositionBlock` in `position.h`: la mobile non mostra né distanza né locatore; provato sul PC, la mobile si compila solo in CI).
- **V3 → v2:** il primo frame (START) diventa un pacchetto START v2 (nominativo, posizione, senza audio, flag NOFEC), poi un pacchetto per frame, **senza parità** (flag NOFEC: chi riceve non la aspetta); l'ultimo porta END, accorciato a un multiplo di 16 byte. Il locatore a 6 caratteri diventa il suo **centro** in lat/lon (la v2 ha solo lat/lon). Il bit RELAYED lo aggiunge il reflector, come per ogni pacchetto v2.
- **V3 → V3:** i frame passano agli altri client col ponte con RELAYED; **un client col ponte non riceve più i pacchetti v2 di voce** (li riceve come frame V3); il **testo** v2 continua ad arrivare a tutti.
- **Un solo canale per tutti:** chi parla per primo (v2 o V3) tiene il canale fino a END o a 3 s senza pacchetti; la voce degli altri si scarta e si conta (`voice_blocked`).
- Le copie doppie dello stesso frame non producono pacchetti; un frame già RELAYED non si traduce né si rimanda.

**Provato sul PC:** `tests/sim/test_voce_ponte.py` (traduzioni, andata e ritorno con audio uguale byte per byte, ricevitore `TurnRx` della voce standard sul turno tradotto, reflector con due nodi v2 e tre V3, un canale solo, capacità, modo 1, ponte spento); `tests/sim/test_reflector_v3.py` e `tests/interop/test_reflector_vs_vlnode.py` (due `vlnode` veri) invariati.
**Patch C++ (09/12/2026):** il ponte è anche nel reflector di produzione: `lib/voicecore/voice_bridge.h` (nuovo file, traduzione) e le modifiche a `reflector_core.{h,cpp}` dentro `reflector/v3.patch` (`kV3CapVoice`, `setVoiceBridge()`, contatori `bridgeV2ToV3`/`bridgeV3ToV2`/`bridgeV3ToV3`). Provato sul PC con `reflector/tests/test_reflector_v3.cpp` (`reflector/build.sh /tmp/refl` e `/tmp/refl/build/test_reflector_v3`: 63 controlli, gli stessi casi del Python: START senza audio, parità vera della v2 scartata, audio identico byte per byte, RELAYED, un solo canale, capacità, modo 1, ponte spento) e prove della v2 invariate. Il reflector non ha ancora un'opzione da riga di comando per spegnere il ponte (`setVoiceBridge(false)` solo da codice).
**Lato nodo (09/12/2026, sul PC):** `firmware/v3/src/refl_client.h` (capacità `kCapVoice`, `setVoice()`, `sendVoice()`, evento `GotVoice`), `voice_repeater.h` (il `Repeater` manda **su** l'originale che sente in aria, **mai** le copie RELAYED né i doppioni, e con `downlink()` trasmette **in aria** i frame che arrivano dal reflector, già RELAYED, solo se l'aria è libera: la radio ha la precedenza, Internet non è affidabile; un turno da Internet chiuso per silenzio fa partire l'identificazione `/N`), `node_net.h` (`setRepeater()` collega i due) e `main_nodo.cpp`. Provato: `firmware/v3/tests/test_voice_repeater.cpp` (due nodi e un filo che fa da reflector: nessun giro a vuoto, nessuna copia RELAYED rimandata su, aria occupata = frame scartato) e `tests/interop/test_voce_ponte_nodo.py` (client del nodo VERO e reflector Python e C++ su socket UDP, con un client v2 finto: la voce V3 arriva tradotta alla v2 e un turno v2 arriva al nodo come frame V3).
**Con un nodo v2 vero (09/12/2026):** `tests/interop/test_voce_ponte_vlnode.py`: il `vlnode` della v2 riceve dal reflector C++ la voce di un nodo V3 tradotta (START + 8 pacchetti del modo 4 validi per il codice v2, nominativo, RELAYED, END solo sull'ultimo, nessuna firma errata). Il `vlnode` trasmette solo voce del modo 1, quindi la direzione v2 → V3 col modo 4 resta provata con pacchetti v2 costruiti a mano (`test_voce_ponte_nodo.py`).
**Non fatto / non provato:** la prova con più nodi V3 che sentono lo stesso turno (il reflector fa passare il primo e scarta gli altri: da verificare in aria); la **latenza e la perdita di Internet** sulla voce; il **collegamento della radio** del nodo (`main_nodo.cpp` si compila solo in CI) e la finestra dati: il nodo in dati è sordo alla voce; nessuna prova con schede o server veri.

### 12b. Scelta del mobile: via rete oppure solo radio, e opzione del reflector (09/12/2026)
**Richiesta dell'autore:** chi usa il mobile decide se farsi ripetere dal nodo **anche in rete** oppure **solo in radio**, come il campo NET per gli invii; e il reflector può spegnere il ponte.
- **Bit «solo radio» (bit 6 del flag del frame VOCE 14/13, solo voce standard).** La mobile con **voce via rete spenta** (`VRETE OFF`) trasmette i frame con quel bit: il nodo li **ripete in aria come sempre** ma **non li manda su** al reflector. Acceso (`VRETE ON`, di partenza), il nodo manda su l'originale che sente. Il bit non cambia il resto del frame; la **voce diretta lo scarta** (bit riservato). Un frame «solo radio» che arrivasse al reflector è rifiutato (e contato).
- **Mobile:** comando `VRETE ON|OFF` (salvato, `CFG` stampa `vrete=0|1`). **App:** nelle impostazioni della scheda il pulsante «Voce anche in rete / Voce solo radio» (come NET per gli invii).
- **Reflector:** `--no-voice-bridge` (C++ e riferimento Python) spegne il ponte per tutti: i nodi V3 non ricevono l'offerta `CAP_VOICE` e le loro voci non si traducono; i nodi v2 restano come prima.
- **Provato sul PC:** `test_voice_repeater.cpp` (VRETE ON: i pacchetti vanno su; OFF: nessuno, ma il nodo ripete in aria e il frame resta valido; la voce diretta scarta il bit), `tests/sim/test_voce_ponte.py` e `reflector/tests/test_reflector_v3.cpp` (frame «solo radio» rifiutato al reflector), `tests/page/run_telefono.js` (pulsante e comando), `tests/interop/test_voce_ponte_vlnode.py` (con `--no-voice-bridge` il `vlnode` non riceve niente). **Non provato su schede**; `main_mobile.cpp` si compila solo in CI.

### 12c. Mappa: nodi V3 in arancione (09/12/2026)
La pagina pubblica `/mappa` disegna i **nodi V3 in arancione** e i nodi v2 in grigio (un nodo si riconosce V3 perché dichiara il V3 negli HELLO). Il `/status.json` pubblico ha per ogni client `"v3":true|false`; durante una trasmissione il fondo segue RX (verde) e TX (rosso) e il **bordo arancione** dice che il nodo è V3. Provato sul PC: `tests/page/run_mappa_reflector.js` e una prova con il vero `vlreflector` e il client del nodo (il JSON porta `"v3":true`). Per vederlo sul server va aggiornato il reflector (`reflector/aggiorna-reflector-v3.sh`).

### 12d. Dashboard e mappa per la voce V3, presentazione del nodo (09/12/2026, trovato nella prima prova col server)
- **La voce V3 compariva solo nel registro** («parla (voce V3)»), non sulla dashboard né sulla mappa, e il nodo V3 non aveva la sua posizione. Due correzioni: (1) il reflector registra ora anche la trasmissione V3 come le altre (stazione in TX, nominativo e posizione dallo START, nodo di provenienza, distanza dal nodo, APRS); il segnaposto `AA00aa` non conta come posizione; (2) il **nodo V3 si presenta al reflector** (`ReflClient::sendNodeInfo`, stesso formato di `node_info.h` della v2): posizione da `LOC`, frequenza di lavoro, modo 4, SSID APRS (di base 11, `NODOSSID <1-15>` per cambiarlo) e il testo «Nodo VoLoRa V3»; parte 3 s dopo il collegamento e poi ogni 10 minuti. Senza `LOC` non parte.
- **Provato sul PC:** `reflector/tests/test_reflector_v3.cpp` (la trasmissione V3 è attiva con nominativo e nodo, e si chiude) e `tests/interop/test_nodo_info.py` (client del nodo vero + `vlreflector` C++: il `/status.json` pubblico ha lat/lon e `v3:true` del nodo, la stazione in TX con nominativo e la distanza dal nodo). **Non provato su schede**: `main_nodo.cpp` si compila solo in CI.
- **Attenzione alla cache dei nodi:** il reflector tiene `nodi.cache` (presentazioni per id del client): un id riusato da un altro nodo mantiene posizione e testo vecchi finché il nuovo non si presenta (visto in prova: «VoLoRa ARI Vinci» su APRS con il nodo di prova).

12e. **La frequenza del nodo in mappa (09/12/2026).** Richiesta dell'autore: IK5PWR ha dovuto cambiare frequenza per disturbi locali, e chi guarda la mappa deve vederlo. Il nodo dichiara già la frequenza di lavoro nella presentazione (`NodeInfo.freqKhz`, sia il nodo V3 sia il nodo v2). `mappa.patch` la porta in `ClientInfo.freqKhz` e nel `/status.json` pubblico come `freqKhz` (in kHz); la pagina `/mappa` scrive accanto al nominativo del nodo «· 440.000 MHz». Il nodo compare sulla mappa solo se ha dichiarato anche la posizione. La frequenza si aggiorna quando il nodo si ripresenta (3 s dopo il collegamento e ogni 10 minuti). Va **aggiornato il reflector** (`aggiorna-reflector-v3.sh`). Provato sul PC (`tests/interop/test_nodo_info.py`), non sul reflector pubblico.

12f. **Nominativo dal ponte e APRS del nodo V3 (09/12/2026).** (1) Il ponte V3→v2 dava il nominativo alla v2 solo se il primo frame del turno era il START con numero 0: se si perdeva, il reflector scriveva «parla (voce V3) <nodo>» senza stazione (log e dashboard del 09/12/2026). Ora il primo START sentito nel turno, anche l'ultimo pacchetto, porta il nominativo (la v2 lo accetta in qualunque pacchetto: `rx_stream.cpp`). (2) Il nodo V3 si chiama `CALL/N` e l'APRS non ammette la barra: la sorgente APRS era «IU5HJU/N-10», scartata. Ora si toglie il «/N»: «IU5HJU-10». Provato sul PC (`test_reflector_v3.cpp`), non sul reflector pubblico: va aggiornato con `aggiorna-reflector-v3.sh`.

12g. **START dedicato nel ponte (09/12/2026).** Vedi `voce-standard-v3.md` §14. V3→v2: il frame START senza audio genera il solo pacchetto START della v2; V2→V3: il START della v2 (senza audio) diventa uno START V3 di 22 byte, e il nominativo si ripete ogni 10 frame e nell'ultimo. Il ponte accetta il nominativo da qualunque pacchetto v2 che lo porta. **Versioni miste:** funzionano. Un reflector vecchio con nodi e mobili nuovi: il START senza audio diventa comunque il START v2 (il ponte vecchio lo trattava già come START con audio zero); in senso inverso il reflector vecchio mette il nominativo nel primo frame con audio, che le mobili nuove accettano. Per avere il START piccolo anche dal lato v2 → V3 serve aggiornare il reflector (`aggiorna-reflector-v3.sh`).

12h. **Rapporto di qualità del nodo V3 (11/12/2026).** Richiesta dell'autore: sulla pagina del reflector il turno passato dal nodo V3 diceva «Qualità collegamento: Non disponibile, rapporto del nodo non ricevuto», mentre un nodo v2 mostra SNR, RSSI, persi in radio e in rete. **Come fa la v2:** il nodo ricostruisce da solo la qualità dei pacchetti che sente in radio (`QualityTracker`, `lib/voicecore/quality_report.*`): RSSI e SNR medi e minimi, pacchetti ricevuti, mancanti (buchi nel numero di sequenza), errori CRC. 1,5 s dopo il pacchetto di fine (4 s senza fine) manda **un solo datagramma firmato** `kNodeQuality` (19 byte, versione 1) al reflector; il reflector lo attacca alla trasmissione dello stesso client e giudica «buona / radio / rete / radio e rete» (`judgeTransmission`: confronta SNR con il limite SF, i pacchetti persi in radio e quelli persi in rete). **Nel V3 (stesso formato, stesso datagramma):** `firmware/v3/src/rx_quality.h` (tracker adattato ai frame VOCE 14/13: sessione 0, modo 4, SF 7; conta solo gli originali sentiti in aria e portati in rete, non le copie RELAYED né la parità), chiamato da `Repeater::onFrame`; a fine turno `VoiceUplink::qualityUp` → `ReflClient::sendQuality`. Il nodo conta gli errori CRC dalla radio (`RadioPort::crcErrors`). **Reflector (`v3.patch`):** per la voce V3 conta ora anche i pacchetti arrivati in rete (`netPackets`) e i buchi del collegamento (`netGaps`), e un rapporto con sessione 0 si attacca al turno V3 più recente dello stesso client che non ne ha già uno. **Provato sul PC:** `firmware/v3/tests/test_rx_quality.cpp` (byte per byte contro `encodeQualityReport` della v2; conteggi: persi, inizio perso, turno nuovo), `test_voice_repeater.cpp` (un rapporto a fine turno), `reflector/tests/test_reflector_v3.cpp` (`testQualitaV3`: verdetto «buona»). **Non provato su schede.** Per vederlo sulla pagina: ricaricare il nodo e aggiornare il reflector (`aggiorna-reflector-v3.sh`): con un reflector vecchio il rapporto arriva ma non si aggancia al turno V3 (resta «non disponibile»).
