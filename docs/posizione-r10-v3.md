# Posizione automatica della mobile a R10 (STUDIO, 16/12/2026, decisioni del 17/12/2026)

**Stato:** idea dell'autore (IU5HJU), studiata; **le sei decisioni aperte sono state approvate il 17/12/2026 (§5).** **Nessun codice scritto, niente provato su schede.** I numeri sono calcolati dai tempi d'aria già in `docs/hello-r10-nodo-v3.md` (HELLO da 17-20 byte a R10 = 1,32 s). Nominativo e posizione si trasmettono sempre (`docs/regole-radioamatoriali.md`): qui non si decide *se*, ma *quando*.

## 1. L'idea
Il nodo a riposo ascolta a R10. La mobile può mandargli da sola **nominativo + posizione** a R10, a tempi scanditi da un contatore:
- **ferma:** ogni 10 minuti;
- **in movimento:** ogni 20 metri.
Il nodo inoltra al registro delle posizioni del reflector (`tools/track_store.h`, `setPositionHandler`): la traccia compare sulla mappa senza lavoro nuovo.

## 2. Costo in tempo d'aria (calcolo)
- Un fotogramma ≈ 1,32 s a R10.
- Fermo, 1 invio/10 min: **0,22 %**. Trascurabile.
- «Ogni 20 m» da solo **non regge**: a 50 km/h (14 m/s) sarebbe un invio ogni 1,4 s.
- Regola proposta: spostamento ≥ 20 m **e** almeno T secondi dall'ultimo invio. Con T = 60 s: 2,2 % per mobile in movimento; con T = 30 s: 4,4 %.
- Tre o quattro mobili in movimento nella stessa zona: 7-9 % (T = 60 s) del canale R10, che serve anche a HELLO e dati. **Punto da misurare.**

## 3. Collisioni
- Nessun ACK (come l'HELLO di sveglia): una posizione persa si recupera con la successiva.
- Controllo del canale (CAD) prima di trasmettere.
- Sfasamento fisso calcolato dal nominativo (hash mod periodo), come i turni dall'orologio del progetto: due mobili ferme non partono insieme.
- Il nodo è half-duplex: mentre riceve una posizione non sente altro. Per questo T non va troppo basso.

## 4. Il blocco quando la mobile è in Voce (il punto da studiare)
**Regola base: la voce vince.** L'invio automatico parte solo se, nello stesso momento:
1. il PTT non è premuto;
2. non si sta ricevendo voce;
3. non è visto il segnale «nodo sveglio» (flag RELAYED) negli ultimi 40 s (la tenuta del nodo).

Se è bloccato, **l'invio non si perde: resta in attesa** e parte appena le condizioni tornano vere (solo l'ultima posizione, non una coda).

| Mobile | Nodo | Come parte la posizione |
|---|---|---|
| Dati | a riposo R10 | a R10, la mobile è già lì: nessun costo |
| Dati | in sessione dati con la mobile | niente beacon: la sessione porta già la posizione |
| Voce, nessuno parla | a riposo R10 | breve uscita a R10 (~1,5 s: 1,3 s di trasmissione + cambio gradino), poi ritorno a R5. In quel tempo la mobile non sente una chiamata |
| Voce, qualcuno parla | sveglio a R5 | il nodo non ascolta R10: **niente beacon R10**. La posizione c'è già nel pacchetto 0 di ogni PTT |

**Correzione (16/12/2026, su indicazione dell'autore):** a R5 in Voce le mobili mandano **sempre** la posizione. Sta nel pacchetto 0 (START senza audio, 22 byte: nominativo, posizione, rapporto) all'inizio di **ogni** trasmissione (`docs/voce-standard-v3.md`, righe sul START e §«Pacchetto 0»). Quindi la posizione in Voce c'è già a ogni PTT; il beacon automatico serve solo **fra un PTT e l'altro**, quando la mobile è in Voce ma nessuno parla da molto. Non c'è nessun difetto da risolvere con questa idea.

## 5. Decisioni dell'autore (17/12/2026: tutte le proposte approvate)
1. **Intervalli:** fermo ogni **10 min**; in movimento spostamento **≥ 20 m e ≥ 60 s** dall'ultimo invio; i 60 s sono il valore di partenza, **regolabile**.
2. **Mobile in Voce, nodo a riposo, nessun PTT da tempo:** la breve uscita a R10 (~1,5 s) è ammessa **solo se** la mobile è ferma da più di 10 min e non c'è PTT né voce da sentire. In movimento vale la regola dei 60 s di §1.
3. ~~**Nessun nodo in ascolto:** la mobile manda solo se ha sentito un nodo negli ultimi 15 min.~~ **REVOCATA dall'autore il 18/12/2026:** il BEACON di posizione a R10 si manda **SEMPRE**, anche senza aver sentito un nodo. Motivo: R10 è più sensibile di R5, quindi il nodo può sentire la mobile anche quando la mobile non sente il nodo; in più, a R5 la posizione viaggia già con ogni PTT. Tolta la condizione dal codice (`pos_beacon.h`, `main_mobile.cpp`).
4. **Soglia «fermo»:** fermo se in 60 s lo spostamento è sotto **20 m** (rumore del GPS, 0,33 m/s). Il rumore del GPS vero non è misurato: da vedere nei log.
5. **Frame:** BEACON tipo 13 con un **sottotipo «posizione»**: 7 B (BEACON) + 1 B (tipo) + 7 B (`kPositionBytes`, `position.h`) = **15 B**. Tempo in aria a R10 calcolato (BW125 SF12 CR4/5, preambolo 8, intestazione e CRC, LDRO): **1,155 s** (con la stessa formula il HELLO da 19 B dà 1,319 s, come misurato). I decoder vecchi lo scartano, come per il BEACON «torno a R10». Da scrivere in `mesh_group.h`.
6. **+20 dBm solo per il beacon:** con 15 B (1,155 s) l'1 % di tempo d'aria vuol dire **un invio ogni ≥ 116 s**. Quindi il +20 vale **da fermo** (10 min = 0,19 %) e **in movimento solo con intervallo ≥ 116 s**; con 60 s (1,9 %) si resta a +17 dBm. Servono ~120 mA: alimentazione e calore da misurare. Il BOOST oggi è sempre spento all'avvio e non si salva: va definito un livello legato al solo beacon.

**Numeri aggiornati col frame da 15 B:** fermo 0,19 %; in movimento a 60 s 1,9 %, a 30 s 3,9 %; tre o quattro mobili in movimento a 60 s: 6-8 % del canale R10 (**da misurare**).

## 7. Misure da fare prima di scrivere codice
- Tempo d'aria vero del fotogramma di posizione a R10.
- Quante mobili in movimento regge un nodo a R10 senza perdere HELLO.
- Perdita di una chiamata voce durante la breve uscita a R10.

## 8. Uscita momentanea su LoRa APRS (rete di Guzman) ogni 10 min (idea dell'autore, 17/12/2026; proposte approvate e parametri letti dal repository, 17/12/2026)

**Stato:** le proposte di §8.4 e §8.6 sono **approvate dall'autore (17/12/2026)**; i parametri (§8.2) sono **letti dai repository pubblici** di Guzman. **Nessun codice, niente provato su schede.** Riguarda la **mobile**; lo stesso meccanismo per il nodo è già in `docs/roadmap-nodo-v3.md` (Road3).

### 8.1 L'idea
Ogni **10 minuti** la mobile cambia **modo e frequenza** per un momento, manda **una posizione** sulla rete LoRa APRS e torna a come era. Si abilita con una **spunta** (di partenza **spenta**). Nominativo e posizione vanno sempre (`docs/regole-radioamatoriali.md`).

### 8.2 Parametri della rete (letti dai repository pubblici, 17/12/2026)
Fonti: `github.com/richonguzman/LoRa_APRS_iGate` (commit `6460b4b`), `.../LoRa_APRS_Tracker` (`971d5b4`), libreria RadioLib 7.6.0 (versione fissata in `common_settings.ini`). Sigla **[G]** = letto nel codice di Guzman; **[R]** = letto nella libreria; **[?]** = non verificato.

| Dato | Valore | Dove |
|---|---|---|
| Frequenza di partenza | **433,775 MHz** (rx e tx) | [G] iGate `data/igate_conf.json`, `configuration.cpp`; Tracker `tracker_conf.json` (profilo 0) |
| Altri profili del Tracker | 434,855 MHz (SF9 CR4/7), 439,9125 MHz (SF12 CR4/5), 915 MHz | [G] `tracker_conf.json` |
| Spreading factor | **12** | [G] |
| Banda | **125 kHz** | [G] |
| Coding rate | **4/5** (`codingRate4 = 5`) | [G] |
| CRC | **acceso** (`setCRC(true)`) | [G] `lora_utils.cpp` |
| Parola di sincronismo | **0x12** (non impostata nel codice di Guzman: vale il valore predefinito della libreria, «privata») | [R] `SX1278.h`, `SX1262.h` (RadioLib 7.6.0) |
| Preambolo | **8 simboli** (predefinito della libreria, non impostato da Guzman) | [R] |
| Potenza | 20 dBm predefinita; limite di corrente SX127x 120 mA | [G] |
| Pacchetto | 3 byte `3C FF 01` + testo APRS | [G] `lora_utils.cpp` (`radio.transmit("\x3c\xff\x01" + packet)`) |
| Testo APRS | `NOMINATIVO>APLRT1,WIDE1-1:` + posizione in **Base91** compressa (+ commento); «APLRT1» è il campo di destinazione del Tracker, «WIDE1-1» il percorso di partenza | [G] Tracker `station_utils.cpp`, `tracker_conf.json` (`path`) |
| Accesso al canale | CAD, poi attesa DIFS e ritardo casuale (BEB); pacchetto scartato se scade | [G] `sendNewPacket` |
| Simbolo del Tracker | scelto per profilo (`[`, `>`, `b`…), tabella `/` | [G] `tracker_conf.json` |

**Confronto con R10 (calcolato):** BW125, SF12, CR4/5 e preambolo 8 sono **uguali a R10**; **cambiano la frequenza** (433,775 contro il canale VoLoRa), **la parola di sincronismo** (0x12 contro la nostra 0x5D) **e il contenuto del pacchetto**. Il cambio è quindi solo frequenza + sincronismo + frame.

**[?] Non verificato:** se tutti gli iGate europei usano questi valori (sono quelli predefiniti dei due progetti); la lunghezza esatta in byte del nostro pacchetto (dipende da nominativo, commento e percorso); se il SX1278/SX1262 delle nostre schede accetta il cambio a caldo di sincronismo e frequenza senza reinizializzare (la v2 l'ha provato per MeshCom, `docs/roadmap-nodo-v3.md`, ma non per questo caso); il tempo di cambio e ritorno.
- 433,775 MHz cade nei canali digitali di `docs/band-plan.md` (433,625-433,775). Frequenza e sincronismo restano **impostabili** nella nostra mobile.

### 8.3 Costo in tempo d'aria (calcolo, formula verificata sul HELLO da 19 B = 1,319 s)
| Pacchetto APRS | Aria a SF12 BW125 | Ogni 10 min |
|---|---|---|
| 45 B | 2,14 s | 0,36 % |
| 60 B | 2,63 s | 0,44 % |
| 80 B | 3,28 s | 0,55 % |
Sotto l'1 % del chip anche a +20 dBm. In più c'è il tempo di **cambio dei parametri e ritorno** (non misurato: **[?]**).

### 8.4 Regole di uscita (proposta, da approvare)
1. **Stessi blocchi di §4:** PTT non premuto, nessuna voce in ricezione, nessun «nodo sveglio» (RELAYED) negli ultimi 40 s, nessuna sessione dati. La voce vince.
2. **Canale libero** (controllo del canale) sulla frequenza APRS prima di trasmettere.
3. Se bloccata, l'uscita **resta in attesa** e parte appena possibile (solo l'ultima posizione).
4. **Ritorno garantito:** un tempo massimo fuori frequenza (proposta 6 s); allo scadere si torna comunque al modo di prima.
5. Serve la posizione valida (GPS o locatore); senza, niente uscita.
6. **Durante l'uscita la mobile è sorda** a VoLoRa (voce, HELLO, dati) per ~3-5 s: il costo vero è questo, non l'aria.

### 8.5 Rapporto con il beacon a R10 (§1-§5)
Sono due cose separate: il beacon a R10 va **al nodo VoLoRa** (traccia sul reflector); questa va **alla rete APRS**. Possono coesistere; la spunta decide solo la seconda.

### 8.6 Decisioni (17/12/2026: tutte le proposte approvate dall'autore)
1. **Spunta:** su pagina di configurazione, comando seriale e app; di partenza **spenta**.
2. **Parametri APRS:** quelli di §8.2, impostabili.
3. **Simbolo e commento:** simbolo da scegliere fra quelli del Tracker; commento «VoLoRa V3 mobile» (da confermare nel testo).
4. **Cadenza:** ogni **10 min** fissi, anche in movimento (la rete APRS è condivisa).
5. **Potenza:** il pacchetto APRS è solo un'uscita del beacon: +17 dBm di base; il +20 vale solo con le regole di §5 punto 6 (con 10 min fra un invio e l'altro, 0,4-0,5 %, rientra nell'1 %), da legare al BOOST.
6. **Mobile in Voce:** l'uscita (3-5 s) solo a PTT fermo da un po', come il punto 2 di §5.

### 8.7 Misure da fare prima del codice
- Un pacchetto reale ricevuto da un iGate (log): conferma che i valori di §8.2 sono quelli della rete in zona.
- Tempo vero di cambio parametri e ritorno sulla scheda.
- Se un iGate vicino sente il pacchetto e lo porta su APRS-IS (dichiarazione dell'autore o log).

## 9. Codice scritto il 17/12/2026 (modo Dati; mai provato su schede)
- **Decisione:** `src/pos_beacon.h` (`PosBeacon`), 29 controlli in `tests/test_pos_beacon.cpp`: fermo ogni 10 minuti; in movimento 20 m dall'ultimo punto mandato **e** 60 s (regolabile, mai sotto 30 s); senza condizione sul nodo sentito (revocata il 18/12/2026); bloccato da PTT, voce in ricezione, nodo sveglio (RELAYED da meno di 40 s) e sessione dati, **senza coda** (parte l'ultima posizione); in modo Voce `excursion` dice che è un'uscita a R10; `boost` dice se l'intervallo (≥ 116 s) permette +20 dBm.
- **Frame:** `mesh::encBeaconPosition` / `decodeBeaconPosition` (15 byte), costruito senza oggetti che esistono solo durante un invio.
- **Scheda mobile** (`main_mobile.cpp`, `posBeaconTick`): **solo modo Dati**. Controllo ogni 2 s, canale libero (CAD), radio a R10, invio, ritorno al gradino dei dati. Comando seriale `POSAUTO ON|OFF|STATO|MOVE <secondi>` (salvato; di base ON). Righe di log `[posizione] ...` con il motivo per cui non si invia.
- **«Nodo sentito»** (superato il 18/12/2026: la condizione non esiste più; storico del 17/12/2026): **non serve nessun BEACON «sono a R10»**. La mobile in Dati ascolta già R10 e sente il **BEACON con l'ora che il nodo manda a R10** (finestra riservata ai nodi, `Repeater::sendTimeBeacon10`, una volta ogni 10 minuti; lo ascoltano anche gli altri nodi a R10, che segnalano l'incompatibilità per doppia copertura). `Station::onBeacon` ora lo conta (`nodeBeacons`, `nodeBeaconAt`, solo nominativi con `/N`) e la posizione automatica lo usa; restano valide anche l'ACK della sonda e il SÌ/NO del dialogo. La mobile in Voce a riposo non ascolta R10 e non ne ha bisogno.
- **Corretto il 17/12/2026 (su indicazione dell'autore):** con il nodo a riposo (R10) `Repeater::loop` non gira (gira solo in modo Voce), quindi il BEACON dell'ora a R10 **non usciva**. Ora il nodo a riposo lo manda da solo, **già a R10 e senza uscite di gradino**: `Repeater::timeBeacon10AtRest` (stessa regola di tempo di `sendTimeBeacon10`: ultimi 2 s di un ciclo da 10 s, ciclo e istante scelti dall'hash del nominativo, una volta ogni 10 minuti, canale occupato = fino a 4 tentativi), chiamato da `NodeRadio::serviceRest` con la radio libera (nessuna sessione, nessuna ricezione, nessun testo in uscita). Provato sul PC (`tests/test_voice_repeater.cpp` 19b, `tests/test_node_radio.cpp` `restBeacon10`); mai su schede. Le uscite a R5 che restano sono quelle già previste (due avvisi d'avvio e il BEACON dell'ora a R5).
- **Voce standard (18/12/2026, su richiesta dell'autore):** la mobile in **Voce standard** manda il BEACON di posizione con una **breve uscita a R10** (`Board::positionExcursion` in `voice_direct_board.h`, chiamata da `posBeaconTick(now, true)`): solo a PTT fermo, senza voce da sentire o da dire, senza START o parità in attesa, con il nodo non sveglio (nessun RELAYED negli ultimi 40 s) e il canale R10 libero (CAD a R10; se occupato riprova fra 2 s). Trasmette (circa 1,2 s) e torna a R5; **in quel tempo la mobile è sorda**. **Solo voce standard**: la voce diretta non è collegata. **Solo codice, compila in CI; mai provato su schede.** Righe di log: `[posizione] uscita a R10 ...`, `[posizione] BEACON di posizione inviato a R10 (... in voce standard)`, `[posizione] niente invio (in voce): <motivo: PTT, voce, nodo sveglio>`.
- **Non fatto:** l'uscita a R10 della **voce diretta**; il **nodo** raccoglie il BEACON di posizione dal 18/12/2026 (solo PC, mai su schede, `docs/copertura-nodi-v3.md` §7) ma non lo manda ancora al reflector; il +20 dBm non è collegato (la potenza resta quella normale).
