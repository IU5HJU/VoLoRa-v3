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
- **Parità XOR 1 ogni 4** pacchetti, come la v2 (decisione del 09/12/2026, su richiesta dell'autore: l'esperienza della v2 si porta, non si rinvia). Costa il 25 % di aria. Frame VOCE con il bit 7 (0x80): seq del primo del gruppo, [quanti nel gruppo][1 se contiene l'ultimo], XOR dei 192 byte di audio. Esce 0,36 s dopo l'ultimo pacchetto del gruppo (dopo la copia del ripetitore) e dopo l'ultimo pacchetto del turno (gruppo parziale, almeno 2). Chi ne perde UNO per gruppo lo rifà (anche il START, ma senza nominativo); due nello stesso gruppo no. In ricezione i pacchetti si ascoltano in ordine e subito; se ne manca uno si aspetta la parità (al massimo fino al gruppo dopo), poi si rinuncia. **Il nodo non ripete la parità** (5 pacchetti + 5 copie ogni 1,92 s non entrano nell'aria con la copia di ogni pacchetto): la usa chi sente chi parla direttamente. `VSTD` mostra «rifatti con la parità N». Provato solo sul PC (`test_voice_repeater.cpp`, caso 16), non su schede.
- **Perché era stata lasciata fuori (errore mio):** avevo scritto «da rivalutare» e rinviato io, senza chiederlo, una cosa che la v2 aveva già provato. Non andava fatto.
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
2. **Ponte reflector V3 (09/12/2026: traduzione v2 <-> V3 nel reflector scritta e provata sul PC, [reflector-v3.md](reflector-v3.md) punto 12; il lato nodo scritto e provato sul PC, `voice_repeater.h` `downlink()`/`setUplink()`, mai su schede):** un turno è un oggetto a flusso (non un NOBJ): da definire come busta (sottotipo nuovo accanto a REFL_INOLTRO 81), con limiti del reflector (~1200 buste/min: a 0,48 s per pacchetto un turno da 30 s sono ~63 buste) e **deduplica** radio/Internet.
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
   - **Tasto volume** (corretto il 08/12/2026: da quando la voce V2 è stata tolta la pressione breve non faceva più niente): a menu chiuso sale di un livello da 1 a 10 e poi riparte da 1, con un tono, e il livello si salva; nei modi Voce è il volume dell'altoparlante, nel modo Dati quello del suono dei tasti. Lo schermo mostra il livello vero («Vol 3/10», «Vol 0/10» se muto) e non più il segnaposto 7.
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

## 7. Strumenti di configurazione e verifica dell'audio (08/12/2026)
Ripresi da quelli della v2 ([taratura-microfono.md](../third_party/VoLoRa-v2/docs/taratura-microfono.md), [verifica-hardware-audio.md](../third_party/VoLoRa-v2/docs/verifica-hardware-audio.md)), **snelliti**: l'hardware è standardizzato, quindi sono rimasti solo quelli che servono davvero. **Compilati dalla CI, provati sul PC (pagina con scheda finta), mai su una scheda.**
| Strumento | Comando sulla scheda | Pagina del telefono (modo esperto, «Verifica audio») | RAM |
|---|---|---|---|
| **Fondo del microfono** | `MICMIS` (3 s di silenzio) e `VMIC <dBFS>` (da −80 a −36; l'AGC lavora sopra fondo + 6 dB) | «Misura il fondo»: scarta le misure sbagliate (silenzio digitale, livello troppo variabile, fondo sopra −36) e imposta VMIC | **nessuna nuova**: `LevelStats` (496 byte) è già dentro `AudioIo` |
| **Test del microfono** | due `MICMIS` | «Prova il microfono»: 3 s di silenzio e 3 s di voce, esito dalla differenza (≥ 15 dB sente) | nessuna |
| **Test altoparlante e microfono** | `TONI` / `TONI RF` | «Suona i toni»: tre toni (500, 1000, 2000 Hz) ascoltati dal microfono con l'algoritmo di Goertzel; con RF la stessa prova mentre la scheda trasmette (rientro di RF nei fili del microfono) | `ToneMeter` 12 byte già in `AudioIo`; con RF un task da 4 kB e un pacchetto da meno di 130 byte **solo durante la prova** |
| **Prova del Codec2** | `PROVACODEC` | «Prova Codec2»: 3 s di voce, due ascolti (senza e con Codec2 3200), livelli e tempi per frame | **48 kB transitori** (75 frame da 640 byte in blocchi separati) + 1,2 kB di stack; rifiuta se la memoria non basta e la restituisce tutta |
**Che cosa pesa davvero sulla RAM.** L'`AudioIo` della v2 pesa circa 44 kB (pre-roll del microfono 20,5 kB, filtri e AGC 8,4 kB, buffer 14,7 kB, statistiche) più i buffer DMA e lo stack del task del microfono: misurati sulla T3, **75 kB dopo l'avvio dell'audio**. Gli strumenti di misura del fondo e dei toni sono **già dentro** quell'oggetto: tenerli o toglierli non cambia la RAM (solo il codice in flash). L'unica voce che pesa è la prova del Codec2: 48 kB **solo mentre dura**, e in modo Voce restano 82,8 kB liberi dopo l'avvio (misura del 08/12/2026), quindi ne avanzano circa 34 kB; in modo Dati non c'è audio e la prova non si può fare. Tolte rispetto alla v2: gli ascolti 3 e 4 del Codec2 (ritmo di ricezione e display, nati per un difetto della v2), la stampa esadecimale dei frame, la pagina Wi-Fi.
**Da misurare su una scheda:** il blocco massimo libero in modo Voce prima della prova del Codec2 (le 75 allocazioni da 640 byte non vogliono un blocco unico), e che `TONI RF` non faccia scattare il watchdog (il pacchetto di prova resta sotto 1,2 s in aria al gradino in uso).

## 8. Voce via rete o solo radio (09/12/2026)
La mobile in voce standard sceglie (`VRETE ON|OFF`, pulsante nell'app) se il nodo che la sente la porta **anche in rete** (di partenza) o la ripete **solo in aria**: bit 6 del flag del frame VOCE 14/13 («solo radio»), la voce diretta lo scarta. Dettagli e prove in [reflector-v3.md](reflector-v3.md) punto 12b.

## 9. Primo avvio in Voce standard (09/12/2026)
Una scheda mobile nuova o cancellata (nessun modo ancora scelto) **parte in Voce standard**, non nei Dati (decisione dell'autore): è il modo che si usa di più e senza riavvii. Senza nominativo la voce non parte (la scheda mostra «SOLO RX / Imposta il nominativo»): dopo `CALL` o dal «Salva» della pagina di configurazione la scheda si riavvia e la voce parte. Il passaggio ai Dati resta dal menu o dalla pagina (con un riavvio). Una scheda che aveva già un modo salvato lo conserva. Compilato dalla CI; non provato su una scheda.

## 10. Prima prova fra due mobili: START perduti e buchi nell'ascolto (09/12/2026)
**Osservato dall'autore (T3 con T3, vicine, RSSI circa −36 dBm):** la voce si sente, ma la ricevente non mostra il nominativo («RX -»), ci sono **piccoli buchi** nell'ascolto e la qualità è **peggiore della v2**. `VSTD` sulla ricevente: «sentiti 55, persi 7, ultimo: -» in un turno di 62 pacchetti: **i 7 persi sono esattamente i 7 pacchetti START** (0, 10, 20, …, 60): i START non arrivano o non si leggono, e ogni START è un decimo dell'audio.
**Non provato sul PC** (la simulazione con due mobili dà nominativo e zero persi): la causa vera non è ancora trovata. Due correzioni, entrambe compilate dalla CI e **non provate su schede**:
1. **START illeggibile ≠ pacchetto perso:** se l'intestazione del START (nominativo, posizione, rapporto) non si legge, l'audio si ascolta lo stesso (`decVoceLoose`); `VSTD` stampa «START illeggibili N, scartati M». Se dopo la correzione i «persi» restano 7 e «START illeggibili» è 0, i START **non arrivano proprio**: allora il difetto è nella radio (trasmissione o ricezione dei pacchetti più lunghi, 214 byte contro 196).
2. **Scorta di ascolto (prebuffer):** a inizio turno si aspettano 2 pacchetti (o al massimo 0,9 s) prima di riprodurre, come la v2 (25 frame); prima si riproduceva subito, a cadenza esatta, e ogni piccolo ritardo di un pacchetto era un buco.
3. **Parità XOR ogni 4 pacchetti** come la v2: inserita il 09/12/2026 (vedi §4). Il nodo non la ripete.

## 11. Causa trovata dei START illeggibili (09/12/2026)

Prova su due schede vere: tutti i START arrivavano illeggibili (sentiti 47, START illeggibili 3, persi 0). La riga di diagnostica di `VSTD` ha dato motivo 2 (posizione) e il blocco `00 BE 4F A5 87 BB BC`: tipo 0 («locatore a lettere») ma con coordinate binarie.
Causa: con `LOC` impostato, `posBlock7` (main_mobile.cpp) usava `encodePosition`, che con `fromGps = false` scrive tipo 0 + coordinate binarie; tutto il resto (positionFromBlock, START della voce) vuole tipo 0 + 6 lettere. Il ricevitore scartava la posizione, e il nodo scartava l'intero START («RX ?»). La mobile senza `LOC` manda spazi e si leggeva: per questo solo una delle due.
Corretto con `locatorBlock` (position.h, provato in `test_voice_repeater.cpp` caso 17) e con la tolleranza del nodo (`vs::dec` usa `decVoceLoose`). Mai visto sul PC perché i test non usavano il percorso del locatore fisso: errore mio.

## 12. Il nodo ascolta sempre; il ripetitore isofrequenza è in più (decisione 09/12/2026)

Regola dell'autore: il nodo V3 si comporta come il nodo v2 collegato a Internet, con in più il ripetitore isofrequenza **attivabile a bisogno**. La spunta **non blocca niente**.
- **Sempre** (basta il nominativo): il nodo ascolta la voce standard V3 (R5), la manda in rete (reflector, salvo il bit «solo radio») e trasmette in radio i flussi che arrivano da Internet (la radio ha la precedenza).
- **Con la spunta «Ripetitore isofrequenza»**, in più: ripete in aria la voce sentita in aria (copia con RELAYED, elezione, identificazione /N).
- Prima del 09/12/2026 la spunta spenta lasciava il nodo senza voce V3: era sbagliato, ed era la ragione per cui «sembrava non ricevere».
- L'identificazione col nominativo /N e la posizione si dicono solo se il nodo ha il locatore (`LOC`).
- OLED: «VOCE V3 FERMA» solo se manca il nominativo; altrimenti RX/NET/TX come descritto.
- Provato sul PC (`test_voice_repeater.cpp` caso 18, `test_node_display.cpp`), non su schede.

## 13. Il nominativo anche nell'ultimo pacchetto (09/12/2026)

Prova su schede: START leggibili, ma «ultimo: -» in un turno di 10 pacchetti (un solo START, il numero 0, forse perso: la parità rifà l'audio ma non l'intestazione). La v2 lo evitava: il pacchetto END porta sempre il nominativo («anche con 0 frame», tx_session.cpp), e un turno di 1 s lo mostrava. Ora anche in V3: START ogni 10 pacchetti **e nell'ultimo** del turno. Costa 22 byte in un solo pacchetto. Provato sul PC (caso 19), non su schede.

## 14. START dedicato, come nella v2 (decisione 09/12/2026)

**Perché.** Prove su schede: il nominativo non compariva. La v2, letta nel codice (`tx_session.cpp`, `rx_stream.cpp`): il pacchetto 0 è un START **piccolo, senza audio**, con nominativo e posizione, che parte subito; il nominativo si ripete ogni 10 pacchetti e **sempre nel END**; chi ascolta lo prende da **qualunque** pacchetto che lo porta. Nella V3 il nominativo stava nel primo pacchetto di audio (214 byte, il più lungo): se si perdeva, per tutto il turno non si sapeva chi parlava.

**Cosa fa ora la voce standard:**
- **Pacchetto 0 = START senza audio** (22 byte: intestazione, nominativo, posizione, rapporto), trasmesso subito all'avvio della trasmissione (`Session::txStartOnly`). L'audio parte dal pacchetto 1.
- **Nominativo anche** nei pacchetti 10, 20, … e **nell'ultimo** del turno (con l'audio).
- **Parità:** il START conta nel gruppo da 4 come audio tutto a zero. Se si perde, la parità rifà il posto ma non il nominativo (arriva dal pacchetto 10 o dall'ultimo).
- **Ricezione:** un frame senza audio mostra subito nominativo e posizione, non entra nella coda audio, non è un buco.
- **Turno massimo:** 62 pacchetti = START + 61 di audio (circa 29 s).
- **Nodo:** ripete e porta in rete il START piccolo come ogni altro frame. Un nodo che sente la **copia ripetuta** di un pacchetto che ha già sentito in originale tace (prima taceva per caso, perché il canale era occupato; con un pacchetto da 30 ms non lo era più).
- **Reflector (ponte):** V3→v2: il START V3 senza audio diventa il START v2; V2→V3: il START v2 diventa un START V3 senza audio. Il nominativo si prende dal primo START **o dal primo pacchetto v2 che lo porta** (ogni 10, END).
- **Voce diretta e dati:** invariati. La voce diretta non manda mai questo START e ne ignora uno sentito; i dati hanno altri tipi di frame.
- Provato sul PC (`test_voice_repeater.cpp` casi 20-21, `test_reflector_v3.cpp`, `test_voce_ponte.py`); su schede non ancora.

**Aggiunta del 09/12/2026 (prova su schede con il START unito all'audio).** «sento IU5HJU» compariva sulla seriale della mobile circa **5 s dopo il PTT** (18:16:19 → 18:16:24, 18:40:45 → 18:40:50), cioè dal pacchetto 10; in un turno di 2 s non compariva mai. Il pacchetto 0 non veniva usato da chi ascolta, il 10 sì, con lo stesso formato e la stessa lunghezza: **il primo pacchetto dopo un po' di silenzio non è utilizzabile** (causa fisica non individuata; sul PC non si riproduce). Il START piccolo è anch'esso il primo pacchetto: per questo **il nominativo è anche nel pacchetto 1** (il primo di audio). Pacchetti con nominativo: **0, 1, 10, 20… e l'ultimo**. Costa 22 byte in un solo pacchetto. Una seconda copia del START a 20 ms è stata provata e scartata: si scontra con la copia del ripetitore. In `VSTD` la riga «ultimo over: …» (`.` sentito, `R` rifatto, `X` perso) dirà se il pacchetto 0 risulta perso (`X` in testa) o sentito: la causa si capirà da lì.

## 15. La logica della voce diretta, ritrovata nel repository (10/12/2026)

Fonti: `voce-v2-nel-v3.md` §6l e §6j, `voce-diretta-portata.md` §5-§9, `voice_direct.h`, `voice_direct_board.h`, `menu_v3.h`.

**Scopo.** Comunicazione punto-punto fra **due mobili V3**, con modi più lenti per la portata (3200 a R5, 1200 a R7, 700C a R8). Il «Voce diretta» sostituisce il Range della v2.

**Come funziona, in ordine:**
1. **Entrambe le mobili in Voce diretta.** A riposo ascoltano a **R10** e il display dice «Attendo una chiamata».
2. **Una chiama.** «Chiama <ultimo>» dal menu, o `VCALL <nominativo>` (da oggi anche dal campo «Chiama» della pagina del telefono). La chiamata (frame VOCE_SESS 14/14, a R10) esce ogni **5 s** per al massimo **25 s**. Schermo di chi chiama: «CERCO…», tempo che scorre.
3. **L'altra risponde.** Misura il livello e risponde ogni 2 s (al massimo 10 s) con nominativo, posizione e RSSI/SNR.
4. **Si sceglie il modo.** Il chiamante lo sceglie dal più debole dei due collegamenti (un solo modo per tutta la sessione, uguale nei due versi) e manda **tre conferme**. Poi **tutte e due passano al gradino del modo**.
5. **Conversazione.** Solo ora il **PTT** trasmette (e solo se l'altra non sta parlando). Primo pacchetto di ogni over con nominativo, posizione e rapporto di ricezione. **Uscita solo a comando** (`VEXIT` o il menu).
6. **Nessuna risposta dopo 25 s:** «NESSUNA risposta da X», poi si torna in ascolto.

**Il PTT, quindi, non funziona prima della chiamata: è la regola, non un guasto.**

**Cosa mancava fra progetto e codice:** «Chiama l'ultimo» chiama «l'ultima stazione ascoltata» (§6l), ma il firmware salvava l'«ultimo» solo dopo una chiamata o una sessione già collegata, **mai dalla voce standard**. Chi arrivava dalla voce standard e passava a «Voce diretta» trovava il menu spento. Corretto il 10/12/2026: la stazione sentita in voce standard diventa l'ultimo da chiamare (e si salva).

**Scartato il 08/12/2026:** l'accordo a voce con il testo V2 `V3 A>B VOX` (la voce V2 non c'è più). Oggi si usa la chiamata.

**Mai provato su schede:** chiamata e risposta a R10, passaggio di gradino, PTT in sessione, i riavvii e il tempo fra le due schede.

## 16. Il CAD chiudeva la trasmissione che lo seguiva (11/12/2026)

**Sintomo:** il nodo non trasmetteva niente in radio (flussi da Internet, ripetizione, identificativo), anche con i contatori «trasmessi» che salivano; «ripetuti dal nodo 0» in tutti i `VSTD` della giornata.
**Causa, letta nel codice:** `BoardRadio::channelBusyV2()` (CAD, copiato dalla v2) lasciava **alzato** il segnale `vl3Irq`. La fine del CAD fa scattare lo stesso interrupt (DIO0) dei pacchetti ricevuti. La v2 lo azzera (`startReceive()` mette `rxFlag_ = false`, `radio_lora.cpp`); la V3 no. Il nodo fa sempre «CAD, poi trasmetto» senza leggere la radio in mezzo: `benchSend` trovava il segnale già alzato, lo scambiava per la fine della trasmissione e la chiudeva subito (`finishTransmit`). In aria usciva al più un transitorio, mai un frame decodificabile.
**Correzione:** il segnale si azzera dopo il CAD e prima di ogni trasmissione (`benchSend` conta quante volte lo trovava già alzato: `txStale`).
**Perché la mobile non lo vedeva:** fra il CAD del PTT e il primo pacchetto passava mezzo secondo di giri di radio, che azzerava il segnale; il START piccolo, invece, parte subito dopo il CAD, quindi ne era colpito.
**Non provato su schede:** va verificato con l'identificativo a mano e con un flusso da Internet.

## 17. I bip di fine trasmissione, come la v2 (11/12/2026)

Richiesta dell'autore. Dalla v2 (`src/ui.cpp`, `src/audio_io.cpp`): due bip, entrambi sul **segnale locale**, nessuno in aria.
- **Fine della MIA trasmissione («roger»):** **1000 Hz, 50 ms**, appena l'ultimo pacchetto è uscito (`UiNotifier::txEnded`). Anche se il turno finisce per il limite dei 30 s.
- **Fine della trasmissione RICEVUTA (OVER):** **800 Hz, 40 ms**, **dopo** che l'ultimo audio è stato riprodotto (`UiNotifier::rxEnded`).
- (La v2 ha anche un bip grave, 300 Hz per 150 ms, quando il PTT viene rifiutato: nel V3 c'è l'avviso sullo schermo, il bip non c'è ancora.)
- Volume dei bip: quello del volume impostato, **senza amplificazione** (`AudioIo::beep`, con la dissolvenza di 5 ms contro i clic); muto con il volume a 0.
- Nel V3: in `voice_direct_board.h`, in voce standard **e** in voce diretta. Il bip di fine trasmissione parte dopo lo stop del microfono, quindi non finisce nel parlato. Compilato solo in CI; non provato su schede.


**Il terzo bip (11/12/2026):** PTT rifiutato = bip grave **300 Hz, 150 ms** (v2: `ui.cpp`, `pttDenied`). Nel V3 suona quando il PTT non parte: voce diretta non collegata, canale occupato (CAD) o l'altra mobile sta parlando. Con i due precedenti sono i tre bip della v2 per la voce: fine mia trasmissione 1000/50, fine ricevuta 800/40, rifiutato 300/150. Non portati: i bip dei menu, del Sysop e dei messaggi (altre funzioni). **Provato solo sul PC (compila e i test passano); i suoni non sono provati su schede.**

## 18. Voce diretta: la ricerca parte da sola (11/12/2026)

**Richiesta dell'autore:** in Voce diretta la ricerca del destinatario a R10 deve partire **in automatico** appena si entra nel modo, usando gli slot dall'orologio (GPS, NTP, beacon); e non è detto che si voglia chiamare l'ultima stazione ascoltata in voce standard. Prima la voce diretta restava muta finché non si chiamava un nominativo noto.

**Decisioni (domande a scelta multipla dell'11/12/2026):** il collegamento parte **solo dopo che l'operatore ha scelto** (anche con una sola stazione trovata); annuncio **ogni 10 s**; la scelta si fa **sul display con i tasti** e **dalla pagina del telefono**; **senza un'ora valida** gli annunci escono a tempo, con CAD e ritardo casuale.

**Come funziona**
1. **Annuncio «CQ diretto»:** frame VOCE_SESS 14/14 di tipo **5** (CQ), destinatario «CQ», con nominativo e posizione; a **R10**, quando la mobile è in ascolto (non in chiamata, non collegata, non in voce standard).
2. **Slot dall'orologio:** con un'ora UTC valida il ciclo è di 10 s in 4 slot da 2 s (i 2 s finali sono riservati ai nodi); lo slot di una mobile viene da un hash del nominativo (`searchSlot()`); un annuncio per ciclo. Senza ora: ogni 10 s più 0-3 s casuali (primo annuncio dopo circa 1 s). Annuncio a canale occupato (CAD): si rimanda di 0,4-1,9 s.
3. **Elenco delle stazioni trovate:** chi sente un annuncio a R10 aggiunge la stazione (nominativo, posizione, livello); una stazione non riascoltata per 35 s esce; massimo 8; ordine dal livello più alto. I propri annunci non entrano.
4. **Scelta:** sul display compare il nominativo grande, sotto locatore, distanza e livello (`JN53ml 4,6km -95dBm`) e «Menu: Chiama» (con più stazioni «2/3 Menu: Chiama»). **Menu → «Chiama X»** chiama la stazione scelta; **Menu → «Prossima 2/3»** passa alla successiva. Se non si sceglie, la scelta è la più forte (si aggiorna da sola); appena si preme «Prossima» resta quella fino a che non sparisce. «Chiama l'ultimo» vale solo se non c'è nessuna stazione trovata. Sulla **pagina del telefono** (voce diretta) c'è l'elenco con un tasto «Chiama» per stazione, riletto ogni 5 s.
5. **Dopo la scelta** vale la procedura di prima: chiamata mirata (VOCE_SESS tipo 1), risposta, tre conferme, passaggio al gradino del modo. Durante chiamata, risposta e collegamento la ricerca tace.
6. **Comandi:** `VTROVATE` (o `VRICERCA`) elenca le stazioni trovate, gli annunci fatti e rimandati, se l'ora UTC c'è; `VCALL` senza nominativo chiama la stazione scelta. Nel registro: `[ricerca] stazioni trovate: N …` quando l'elenco cambia.

**Costo in aria:** il frame da 25 byte a R10 dura circa **1,5 s** (calcolato con `frame_airtime_s`): un annuncio ogni 10 s occupa circa il **15 %** del canale per mobile, non il 10 % che avevo detto prima. Con più mobili gli slot (5) si dividono e due mobili con lo stesso slot collidono (il CAD e il ritardo casuale non valgono con l'ora: si sovrappongono fino al ciclo dopo, dove si riprova nello stesso slot; da valutare se serve un salto di slot).

**Provato sul PC:** `firmware/v3/tests/test_voice_direct.cpp` (`searchTests`: slot dall'orologio, senza ora, scadenza, ordine, CAD, nessun annuncio in chiamata/collegamento/voce standard), vettori del riferimento Python per il tipo 5 (`tools/frame_mesh.py`, `VOCE_SESS_CQ`), `test_menu_v3.cpp` («Prossima»), `test_display.cpp` (schermo), `tests/page/run_telefono.js` (elenco e «Chiama» nella pagina). **Non provato su schede**; la compilazione del firmware della mobile la fa la CI.

**Aggiunta (11/12/2026): l'ora per gli slot.** Il CQ porta l'ora UTC di chi lo manda (9 byte in più, 34 byte invece di 25) e il nodo manda ogni minuto un BEACON con l'ora presa da NTP: dettagli e limiti in [coordinamento-orario.md](coordinamento-orario.md) §9. Senza nessuna ora la ricerca resta a tempo con CAD e ritardo casuale.

**Avvio sempre in Voce standard (12/12/2026, richiesta dell'autore, trovata sulla scheda):** una mobile che si accendeva in Voce diretta si annunciava da sola a R10 (la ricerca automatica del §18), anche senza antenna. Ora **all'accensione, al tasto di reset, dopo una caduta di tensione o un blocco la scheda riparte sempre in Voce standard**, anche se era stata spenta in Diretta (lo dice una riga all'avvio: `[avvio] accesa in Voce diretta: riparte in VOCE STANDARD`). Dopo un **riavvio fatto dal firmware** (passaggio da e verso i Dati, cambio di nominativo o di impostazioni) il modo salvato resta com'era. I Dati restano come salvati: non trasmettono da soli. La Voce diretta si sceglie dal menu o con `MODO VDIR`. **Compila in CI; non provato su schede.**

**TX e RX sull'OLED durante la ricerca (12/12/2026, richiesta dell'autore):** la scheda in Voce diretta trasmette da sola un annuncio ogni 10 s, e deve vederlo. In fondo alla riga grande: **`CERCO...TX`** per 2,5 s dopo che ha **davvero trasmesso** l'annuncio (non se è stato rimandato per canale occupato), **`CERCO...RX`** per 2 s dopo che ne ha **sentito** uno di un'altra stazione. Con una stazione trovata la riga grande porta il nominativo e la stessa indicazione (`IK5PWR TX`, `IK5PWR RX`). Nota: la trasmissione blocca il ciclo per circa 1,5 s, quindi lo schermo si aggiorna **subito dopo** l'annuncio, non durante. Provato sul PC (`test_display.cpp`, `test_voice_direct.cpp`); compila in CI; non visto su una scheda.
