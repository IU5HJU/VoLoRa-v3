# Voce standard V3 (Codec2 3200) per i nodi V3 — progetto

**Stato (08/12/2026): PROGETTO, nessun codice nuovo.** Decisioni dell'autore di oggi, prese con domande a scelta multipla. Niente di questo è provato su schede vere: la voce diretta V3 su cui poggia è provata solo sul PC.

## 1. Perché
Nel firmware V3 era rimasta anche la voce V2 («errore mio», dice l'autore): funziona, ma costa ~168 kB di RAM (Codec2 41, AudioIo ~75, VoiceNode 50) e sulla T3 e sulla T-Beam il margine è di pochi kB (crash osservati, vedi [voce-v2-nel-v3.md](voce-v2-nel-v3.md)). Nodi e mobili V3 si progettano da zero in V3: la v2 diventa **esperienza e documentazione**, non un vincolo.

## 2. Decisioni (08/12/2026)
| Tema | Decisione |
|---|---|
| Ruolo della v2 | **Solo esperienza.** Nuovo protocollo in aria (sync V3 0x5D, frame V3). **Nessuna compatibilità in aria** con le schede V2. Il repository e l'infrastruttura v2 **non si toccano**. |
| Profilo | **Standard bloccato: Codec2 3200 a R5, nessuna negoziazione, nessuna sessione**, PTT a turni, tutti in ascolto (broadcast per molti, come la «Diretta standard»). |
| Funzione del nodo | **Ripetitore voce V3** e **ponte via reflector V3** (la radio resta primaria: Internet non è affidabile). |
| Testi | I testi V2 (modo 7) del dialogo nodo-mobile passano ai **frame TESTO V3 14/12**; `node_v2text.h` resta solo finché serve alle prove, poi si toglie. |
| Regole fisse | Nominativo, rapporto e posizione sempre trasmessi; nessuna privacy; frequenze e potenza come in CLAUDE.md. |

## 3. Cosa si riusa dalla v2 (esperienza, non codice in aria)
Da `third_party/VoLoRa-v2/docs/protocollo.md`, `ripetitore.md`, `studio-ripetitore.md`:
- **Pacchetto da 0,48 s = 12 frame Codec2 da 40 ms** (192 byte di audio a 3200).
- **Turno massimo 30 s**, **PTT**, **CAD prima di trasmettere**, pausa fra pacchetti.
- **Nominativo in START/END e ripetuto periodicamente**, posizione nello START (7 byte), flag **RELAYED**.
- **Parità XOR 1 ogni 4** pacchetti: da rivalutare (costa il 25 % di aria; in V3 si decide con le prove di perdita).
- **Ripetitore a due schede RX/TX**: in V3 il nodo ha una radio sola (T3) e arbitra fra voce e dati: l'arbitro è già scritto ([tools/sim_arbitro.py](../tools/sim_arbitro.py)).
- **Profili Standard/Range/Messaggio**: qui si tiene **solo Standard**.
Lezioni negative: la RAM (un solo oggetto voce, niente VoiceNode a 50 kB), il comando via seriale/BLE che tiene buffer fissi, il riavvio per cambiare modo.

## 4. Formato proposto (da confermare)
Si riusa il **frame VOCE 14/13** della voce diretta ([voce-diretta-portata.md](voce-diretta-portata.md) §8) con **modo = 0 fisso (3200 a R5)**, senza VOCE_SESS 14/14:
`0x3E 0x0D | flag (START, ultimo, modo=0) | sequenza | [solo START: nominativo 6 + posizione 7 + rapporto 5] | audio 192`.
Frame da 196 byte (214 con START), in aria 0,16 s, **occupazione 33 %**. Da fissare: nominativo anche ogni N pacchetti per chi entra a metà turno; flag RELAYED per il ripetitore; identificativo di turno per la deduplica fra nodo e ponte.

**Passo 1 fatto sul PC (08/12/2026):** [tools/voce_standard.py](../tools/voce_standard.py) e [tests/sim/test_voce_standard.py](../tests/sim/test_voce_standard.py). Scelte del riferimento:
- **RELAYED = bit 5 del flag** del frame VOCE 14/13 (la voce diretta V3 scarta i frame con quel bit, perché riservato: nessuna confusione fra le due voci). Un frame RELAYED non si ripete mai.
- **START nel pacchetto 0 e ogni 10** (come la v2): chi entra a metà turno sente l'audio subito e ha il nominativo al prossimo START (al massimo 4,8 s).
- **Deduplica per (turno, sequenza):** la copia ripetuta arriva entro 0,3 s dall'originale ed è scartata; un seq 0 già visto dopo più di 0,3 s è un nuovo turno; fine turno dal flag o dopo 1,5 s di silenzio.
- **Un solo ripetitore per turno.** La prima versione (elezione a slot casuali da 20 ms a ogni pacchetto) **peggiorava con il numero di ripetitori** per le collisioni: consegna a un ascoltatore lontano 81 % con 1, 77 % con 2, 71 % con 3, 65 % con 4. Con **un ripetitore per turno** (il primo che vince l'elezione al pacchetto 0; gli altri, sentita la sua copia RELAYED, tacciono fino a fine turno) resta 80-81 % con 1-4 ripetitori e le collisioni scendono sotto l'1 %. Simulazione con perdita 10 % per ogni collegamento, tutti i ripetitori a portata fra loro: non copre ripetitori fuori portata fra loro (lì ne servono più d'uno, regola del gruppo).
- **Tempi:** la copia ripetuta (6 slot da 20 ms + 0,169 s di aria) finisce in 0,458 s, prima del pacchetto dopo del mobile (0,48 s): è stretto, **da verificare in aria** (commutazione TX/RX e preambolo reali).

**Regola dell'autore (08/12/2026): due ripetitori che si ascoltano vanno impostati su frequenze diverse.** È la risposta al caso che la simulazione non copriva e al problema delle collisioni: due nodi con le coperture sovrapposte e a portata radio l'uno dell'altro **non stanno sulla stessa frequenza** (ognuno ha il suo canale, configurabile; il mobile sceglie il canale del nodo che vuole usare). Restano **in isofrequenza solo i nodi distanti**, che non si sentono fra loro e hanno al massimo una zona di sovrapposizione limitata dove passa il mobile: per quelli vale l'elezione del [voting in isofrequenza](voting-isofrequenza.md) (§6b qui sotto). Questo toglie dal caso comune il «un ripetitore per turno» deciso ascoltando la copia RELAYED, che resta come rete di sicurezza.

## 5. Il nodo
1. **Ripetitore:** riceve un turno, lo ritrasmette sulla stessa frequenza a pacchetti, con le regole del gruppo di ripetitori ([simulatore-mesh.md](simulatore-mesh.md)); marca RELAYED; un solo ripetitore per turno (elezione/voting via radio, [voting-isofrequenza.md](voting-isofrequenza.md)).
2. **Ponte reflector V3:** un turno è un oggetto a flusso (non un NOBJ): da definire come busta (sottotipo nuovo accanto a REFL_INOLTRO 81), con limiti del reflector (~1200 buste/min: a 0,48 s per pacchetto un turno da 30 s sono ~63 buste) e **deduplica** radio/Internet.
3. **Arbitro radio:** voce in precedenza assoluta sui dati (già deciso).
4. **RAM:** un solo percorso voce V3 (`voice_direct_board.h`: AudioIo + Codec2, senza VoiceNode); la V2 esce dall'ambiente nodo.

## 5b. Il ripetitore ISO frequenza (decisioni dell'08/12/2026)
Riferimento e prove: `conflitti`, `ritardo_elezione`, `Identificazione`, `Memoria` in [tools/voce_standard.py](../tools/voce_standard.py). Il quadro generale resta [voting-isofrequenza.md](voting-isofrequenza.md).
1. **Nodi che si ascoltano: frequenze diverse.** Il firmware lo **controlla e avvisa**: ogni nodo manda il frame NODO (14/8, con il suo canale) sul canale di incontro; se ne sente uno, negli ultimi 30 minuti, su un canale che **si sovrappone al suo** (distanza sotto 250 kHz) lo segnala su OLED, seriale e app, e **non ripete la voce** finché il sysop non cambia canale. Non cambia canale da solo (il mobile non lo troverebbe più).
2. **Isofrequenza solo fra nodi distanti**, con una zona di sovrapposizione limitata dove passa il mobile.
3. **Elezione: solo ascolto e ritardo per qualità** (scelta dell'autore): prima di ripetire un turno a riposo il nodo aspetta da 0 ms (margine di 20 dB o più) a 200 ms (0 dB); se in quel tempo sente partire un altro nodo (RELAYED), non ripete; una volta eletto resta il ripetitore di tutto il turno.
   **Limite dichiarato:** nodi che non si sentono fra loro non possono accorgersi l'uno dell'altro: nella zona di sovrapposizione partono **tutti e due** (le simulazioni di voting-isofrequenza.md danno 100 % di doppio accesso quando i nodi non si sentono e manca il canale di servizio; 9-15 % se si sentono e votano solo con l'ascolto). Con la regola 1 i nodi che si sentono sono già su frequenze diverse, quindi **l'ascolto da solo protegge poco**: l'elezione per ritardo resta utile solo nei casi al limite (si sentono male). La **zona di sovrapposizione** fra due nodi ISO che non si sentono va quindi trattata come non protetta; la via per proteggerla è il voto sul canale di servizio a 144,900 MHz con la seconda scheda (già deciso per il V3, [voting-isofrequenza.md](voting-isofrequenza.md) §4), da riprendere se le prove la mostrano necessaria.
4. **Il mobile sa chi lo ripete** dall'**identificazione del nodo** (nominativo /N): ogni 10 minuti mentre lavora e a fine conversazione (30 s senza turni), mai se non ha ripetuto nulla dall'ultima volta; il mobile mostra l'ultimo nodo sentito. Nessun campo in più nel frame.
5. **Memoria del vincitore:** per nominativo, **5 minuti, isteresi 3 dB**; **non si cambia nodo a metà turno**.

## 6. Piano
1. (PC, **fatto**) `tools/voce_standard.py` riferimento: frame fisso, turno, deduplica, RELAYED, ritardo di elezione, conflitti di frequenza, identificazione, memoria del vincitore.
2. (PC) simulatore: ripetitore a più nodi + ponte reflector con perdita e doppio percorso.
3. (C++, **fatto sul PC**) [firmware/v3/src/voice_std.h](../firmware/v3/src/voice_std.h): pacchetto, copia RELAYED, `TurnRx`, ritardo, conflitti, `Identification`, `Memory`; senza memoria dinamica (`TurnRx` meno di 400 byte, tutto il resto sono pochi byte). Prove: `tests/test_voice_std.cpp` contro `tests/vettori/vocestandard.txt` (generato dal riferimento Python: 60 pacchetti, 60 copie RELAYED, 240 decodifiche anche di frame rovinati o di altro modo, 80 tracce di ricezione con copie doppie, perdite e turni senza flag di fine, 45 ritardi, 60 conflitti, 40 memorie, 40 identificazioni; 1002 controlli). **Non ancora collegato al firmware**: manca il guscio con microfono, Codec2 e radio (passo 4).
4. **Guscio (fatto sul PC e compilato dalla CI, non nel menu):**
   - [firmware/v3/src/voice_repeater.h](../firmware/v3/src/voice_repeater.h): il **ripetitore del nodo**, senza Arduino e senza memoria dinamica, con la radio come porta (`RadioPort`): elezione per ritardo di qualità, un ripetitore per turno, rinuncia se sente un RELAYED o il canale occupato, nessuna ripetizione con un conflitto di frequenza, chiusura del turno per silenzio, identificazione col /N. **Non ha PTT, audio né Codec2.**
   - **La voce delle mobili non è un secondo codice: è la sessione della voce diretta BLOCCATA** (`Session::begin(..., locked = true)` in [voice_direct.h](../firmware/v3/src/voice_direct.h)): sempre collegata, modo 0 (3200 a R5), nessuna chiamata né negoziazione; ascolta chiunque, scarta le copie doppie (diretta e ripetuta, bit RELAYED), manda lo START ogni 10 pacchetti, rifiuta il PTT a canale occupato (CAD) e chiude il turno a 62 pacchetti con il flag di fine. Lo stesso audio, lo stesso Codec2 e lo stesso PTT del guscio ([voice_direct_board.h](../firmware/v3/src/voice_direct_board.h)). Scelta dell'autore (08/12/2026): *trattare la voce standard come una voce diretta bloccata è più semplice che scrivere due cose uguali e parallele*; la prima versione aveva una stazione e un guscio paralleli e sono stati tolti.
   - Prove: `tests/test_voice_repeater.cpp` con un mezzo radio simulato (chi sente chi, perdite, sovrapposizioni che azzerano la ricezione, CAD): diretta, ripetitore con un ascoltatore lontano, due nodi che si sentono (ripete solo il migliore, nessuna collisione), conflitto di frequenza, PTT rifiutato a canale occupato, turno massimo, pacchetti persi, identificazione (46 controlli).
   - **Il nodo-ripetitore non ha bisogno di Codec2 né dell'audio**: ritrasmette i pacchetti così come sono. La RAM della voce V2 (circa 168 kB) per il nodo non serve: la stazione occupa meno di 4,5 kB.
   - **Scoperta dalla simulazione:** se il PTT viene rilasciato subito dopo un pacchetto, l'ultimo pacchetto (corto) esce mentre il ripetitore sta ritrasmettendo il precedente e **lo copre** (il ripetitore non sente mentre trasmette): si perdono la coda dell'audio e il flag di fine. Regola adottata: se l'ultimo pacchetto è uscito da meno di 0,36 s, **quello di fine aspetta la cadenza di 0,48 s** (fino a mezzo secondo di ritardo sulla coda). Da verificare in aria.
   - **Identificazione corretta:** la prima identificazione del nodo arriva a 10 minuti dall'inizio dell'attività (o a 30 s dalla fine di una conversazione), non subito; il riferimento Python e il C++ sono stati allineati e i vettori rigenerati.
   - **Ancora da fare:** il collegamento del ruolo Node al nodo T3 (arbitro voce/dati, radio condivisa con il FSK dei dati), la memoria del vincitore (serve il margine degli altri nodi: senza voto non c'è) e le voci di menu del mobile.
5. **Ruolo ripetitore nel nodo T3 (fatto sul PC e compilato dalla CI, mai provato in aria).** `NodeRadio::setRepeater()` ([node_radio.h](../firmware/v3/src/node_radio.h)) e il cablaggio in [main_nodo.cpp](../firmware/v3/src/main_nodo.cpp):
   - **Comandi:** `CALL`, `LOC` (il ripetitore trasmette nominativo e posizione, sempre: senza non parte), poi `RIPETITORE ON` (salvato; si applica al riavvio), `RIPETITORE STATO` (pacchetti ripetuti, sentiti, doppi, persi, identificazioni, conflitti di frequenza), `RIPETITORE OFF`. `NODOVISTO <nominativo/N> <kHz>` annota un altro nodo per provare il controllo dei conflitti finché il frame NODO non arriva dalla radio.
   - **Cosa cambia con il ripetitore acceso:** la «voce» del nodo non è più quella dei testi V2 ma la **voce standard V3 (R5, sync V3)**; la stazione legge la radio e ripete; **i testi del dialogo con i mobili passano a frame TESTO 14/12** (due copie a 1 s, stesso identificativo, scarto della seconda) invece dei testi V2. Spento, il nodo si comporta come prima (testi V2).
   - **Precedenza della voce:** la radio non passa ai dati finché c'è un turno aperto o un pacchetto da ripetere (turno chiuso 1,5 s dopo l'ultimo pacchetto o dal flag di fine); a turno chiuso passa ai dati. **Limite noto:** con la radio sui dati (FSK) il nodo è **sordo alla voce**: un turno che comincia in quel momento non viene ripetuto. Le finestre dati brevi (20 s di dati e 5 s di ascolto, regola dell'arbitro di `tools/sim_arbitro.py`) **non sono ancora realizzate** nel nodo.
   - **Trasmissione:** in modalità ripetitore il nodo trasmette in modo bloccante (`benchSend`, 0,16-0,17 s a pacchetto) e segnala la fine al giro dopo.
   - **Non c'è ancora la prova in aria:** il mobile non ha ancora la voce di menu «Voce standard» (guscio compilato ma non raggiungibile), quindi il ripetitore non ha un interlocutore vero.
   - Prove sul PC: `tests/test_node_radio.cpp` (ripetitore dentro le porte radio: ripetizione verso un ascoltatore lontano, dati che aspettano la fine del turno, dialogo con TESTO V3 in due copie, nessuna ripetizione con un conflitto di frequenza).
6. **Mobile con tre modi, senza la voce V2 (fatto il 08/12/2026, compilato dalla CI, mai provato su una scheda).** Decisione dell'autore dopo che avevo aggiunto la voce standard come quarto modo accanto alla V2: **la voce V2 è tolta dal mobile**. I modi sono:
   - **Voce standard** (V3 bloccata a Codec2 3200, R5, nessuna sessione né negoziazione, PTT a turni, tutti in ascolto);
   - **Voce diretta** (Codec2 da 3200 a 700C, sessione a due con negoziazione, come già deciso il 03-05/12/2026);
   - **Dati** (immagini).
   **Fra le due voci si passa a caldo, senza riavvio**: il guscio è **uno solo** (`voice_direct_board.h`) con **un solo audio e un solo Codec2**; `Board::setSub` ferma il microfono e fa ripartire la sessione da capo (standard = bloccata, diretta = in ascolto a R10). **Il Codec2 non si ricrea al passaggio**: la voce standard usa il 3200 e la sessione diretta parte dal 3200; si ricrea solo se la sessione diretta sceglie 1200 o 700C (e si rifà una volta tornando alla standard). La frammentazione dell'heap resta da misurare su una scheda vera. **Da e verso i Dati si riavvia** (le immagini vogliono la RAM) e il menu chiede conferma. Dopo un riavvio si torna sulla voce usata per ultima (`vsub`).
   - **Menu** (rifatto, `menu_v3.h`, 99 controlli): voce standard → «Voce diretta» (subito), «Passa ai DATI», Potenza, GPS, Informazioni; voce diretta → «Chiama <ultimo>», «Voce standard» (subito), «Passa ai DATI», …; Dati → «Passa a VOCE STD», «Passa a VOCE DIR», … Seriale: `MODO DATI|VSTD|VDIR|VOCE`, `VSTD` (statistiche), `VCALL`, `VEXIT`, `VOL`, `VMIC`.
   - **Tolto dal mobile** (con la voce V2): la richiesta di dati in voce V2 prima dell'invio, la voce diretta standard della v2, il Sysop che trasmette dalla mobile (l'app non può più mandare comandi ai ripetitori v2 dal telefono), il ritorno automatico ai dati. **Da rifare in V3:** il dialogo con il nodo come TESTO 14/12 (il nodo lo parla già, la mobile no).
   - **Tolti dal repository (pulizia del 08/12/2026):** `voice_v2.h`, `mode_handoff.h`, `radio_arb.h` e i loro test (`test_handoff`, `test_radio_arb`). Gli ambienti PlatformIO `mobile_voce_*` mantengono il nome (servono per l'audio e il Codec2 della v2 in `lib/`, che sono codice di basso livello e non la voce V2).
   - **Come provarlo in aria:** due mobili (o mobile e nodo con `RIPETITORE ON`) nel modo Voce standard: parlare con il PTT, guardare `VSTD` sul ricevente e `RIPETITORE STATO` sul nodo; poi passare dal menu alla Voce diretta e `Chiama` (a caldo). Da segnalare: parlato, tempi di codifica/decodifica (`VSTD`), RAM dopo il passaggio fra le due voci (il Codec2 si ricrea solo se la sessione diretta sceglie 1200 o 700C), pacchetti persi.
7. Rimozione di `node_v2text.h` e dei testi V2 dal nodo, dopo la prova.
8. Scheda: una T3 e un mobile V3, **prima solo in aria a corto raggio**, poi ripetitore, poi ponte.
Aggiornare allora anche `docs/compatibilita-v2.md` e la regola in CLAUDE.md («i nodi continuano a usare la V2 per la voce»): **non più valida per i nodi V3 dopo questa decisione**.

## 7. Provato / non provato
- Provato sul PC: frame VOCE 14/13 e scala dei modi (vettori contro il riferimento), voce diretta fra due mobili simulati.
- **Non provato su scheda:** tutto l'audio V3, la RAM, il ripetitore V3, il ponte, la coesistenza con le V2 vicine sulla stessa frequenza (le V2 non decodificano i frame V3).
