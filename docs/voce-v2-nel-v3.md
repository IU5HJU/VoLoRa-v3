> **STORICO (08/12/2026): la voce V2 è abbandonata nel firmware V3.** Questo documento descrive come era stata portata nel V3; la voce di oggi è in [voce-standard-v3.md](voce-standard-v3.md) (voce standard e voce diretta, a caldo fra loro, più i Dati).

# La voce V2 dentro il firmware V3 mobile: piano, architettura e stato

> **Aggiornamento 03/12/2026 (snellimento):** Wi-Fi della scheda e pagina per iPhone **tolti**; testi predeterminati nell'**app** (C_TEXT_SEND con il testo); Sysop **nell'app** (firma e verifica nel telefono, `C_SYSOP_TX`/`E_SYSOP_RX`); registro della scheda via Bluetooth (`C_LOG`/`E_LOG`). Dettagli e misure in [snellimento-firmware.md](snellimento-firmware.md). Dove questa pagina parla di Wi-Fi, iPhone, WebSocket o cinque testi nella scheda, vale quanto detto qui.

**Stato (03/12/2026):** il firmware esiste e **compila in CI** (ambienti `mobile_voce_t3`, `mobile_voce_tbeam1262`, `mobile_voce_tbeam1278`); **non è mai stato eseguito su una scheda**. La logica nuova (arbitro della radio, schermate) è provata sul PC; la voce vera (audio, Codec2, radio, PTT) è il codice della v2, che la v2 ha già provato su schede, ma **l'insieme V2 + V3 sulla stessa scheda non è provato**. Le prove da fare sono nel §7.

## 1. Il problema e le decisioni
Fino al 03/12/2026 il firmware mobile V3 faceva solo immagini, testi e beacon: **una scheda V3 non parlava in voce** e non poteva dialogare con le schede V2. Regole di progetto che restano ([compatibilita-v2.md](compatibilita-v2.md)): l'infrastruttura V2 non si modifica; nodi, ripetitori e mobili **usano la V2 per la voce in tempo reale a 3200**; il V3 riusa il codice V2 invece di riscriverlo.

Decisioni dell'autore (03/12/2026, risposte a scelta multipla):
- **Una radio sola:** *voce V2 di base, dati a comando*. All'accensione la scheda ascolta e parla in V2 come una scheda V2; i dati V3 (immagini, testi, gruppo di ripetitori) prendono la radio quando servono e la restituiscono da soli.
- **Schede:** T3 V1.6.1, T-Beam V1.2 con SX1262 e con SX1278 (le schede dove la v2 ha la voce). La Heltec V3 resta senza voce (la v2 non l'ha mai avuta lì).
- **Voce diretta con TRE sottomenu** (decisione del 03/12/2026, dopo la correzione): **Diretta standard**, **Alte prestazioni**, **Alta qualità** (vedi §3b).
- **Della v2 resta solo la voce V2 (3200), immutata** (decisione del 03/12/2026): è la modalità **Standard** del menu. **Range** è sostituita dalla **Voce diretta V3** (era di fatto una diretta con un po' più di portata teorica), con i due sottomenu decisi **Lunga portata** e **Alta qualità** ([voce-diretta-portata.md](voce-diretta-portata.md)); la **Diretta della v2** (stessa voce su frequenza propria) idem; il **Messaggio della v2** è sostituito dal **messaggio vocale V3**, che segue le regole delle immagini ([messaggi-v3.md](messaggi-v3.md)). **Nessun riavvio** per cambiare modo: la scala R14-R0 e il 2,4 GHz del V3 permettono di cambiarlo a caldo.
- **Punto fermo del protocollo V3:** restare **compatibile con le infrastrutture V2 esistenti** (nodi, ripetitori, reflector, mobili V2). **In futuro** si studierà un protocollo standard con **G.711** per i **nodi casalinghi a cortissima distanza** (qualità audio maggiore) e un **reflector** che gestisca ingressi Codec2 e uscite G.711 e viceversa (transcodifica): è uno **studio futuro**, non è nel firmware né nella V2.
- **Display:** quello già deciso in [display-v3.md](display-v3.md) (disposizione **B**: la v2 intatta con gli elementi V3 sulla riga libera), con la lettera del profilo e il volume veri.

## 2. Architettura
```
            ┌──────────────── main_mobile.cpp (V3) ────────────────┐
 PTT, VOL ─►│ menu e tasti (menu.h)   display OLED (display_model.h) │
            │                                                          │
            │  RadioArb (radio_arb.h): voce di base, dati a comando   │
            │      │                                  │                │
            │   modo VOCE                          modo DATI           │
            │      ▼                                  ▼                │
            │ vv2::Host (voice_v2.h)         Station V3 (medium.h)    │
            └──────┬───────────────────────────────┬──────────────────┘
                   ▼                               ▼
   codice della v2, NON modificato          driver radio V3 (radio_board.h)
   VoiceNode, Codec2, AudioIo, RadioLora           BoardRadio, rung R0-R14
                   └──────────── stesso chip radio ───────────┘
```
- **Il codice della v2 non è copiato né modificato:** `firmware/v3/lib/voicecore` è un collegamento simbolico a `third_party/VoLoRa-v2/lib/voicecore`; `firmware/v3/lib/v2src/` contiene i collegamenti ai file `radio_lora`, `audio_io`, `codec2_adapter`, pin e `user_config.h`. La CI scarica il submodule (`submodules: true`).
- **`vv2::Host`** (`voice_v2.h`) è la colla: impostazioni dalle preferenze del V3, `Notifier` (porta gli eventi della `VoiceNode` sullo schermo V3), PTT, volume, comandi seriali.
- **`RadioArb`** (`radio_arb.h`, provato in `tests/test_radio_arb.cpp`, 20 controlli) decide chi ha la radio:
  - **Voce → dati** quando la `Station` ha lavoro (`Station::wantsRadio`: invio dal telefono, avvio del gruppo, ping-pong, testi, beacon in scadenza) **e la voce è a riposo**; o con la voce di menu **«Dati V3 (ascolto)»** (due minuti sul canale dati, per ricevere).
  - **Dati → voce** da soli **20 s** dopo l'ultima attività, o subito con un PTT a dati fermi.
  - **PTT con i dati in corso:** rifiutato, avviso «DATI V3 IN CORSO».
  - Il cambio riconfigura il chip: voce → dati con `BoardRadio::setRung`, dati → voce con `RadioLora::fskEnd()` della v2 (reset del chip e parametri del profilo).
- **Tutto sullo heap:** la RAM statica del V3 era già al limite (`.dram0.bss`): `Host`, `AudioIo`, `Codec2Adapter`, `RadioLora`, `VoiceNode` sono creati con `new`. **Il margine di heap a runtime non è misurato**: il V3 (Bluetooth NimBLE, Wi-Fi, Station) più la voce potrebbe non starci sulla T3; l'avvio stampa `[avvio] heap libero dopo la voce V2`.

## 3. Cosa fa il firmware con la voce
| Funzione | Dove | Note |
|---|---|---|
| Voce in tempo reale **Standard** (Codec2 3200, SF7/BW250, 433,475 MHz di base) | `VoiceNode` della v2 | **l'unica modalità della v2**; è anche il **modo S** della voce diretta |
| **Diretta standard** (menu Voce diretta) | `VoiceNode` della v2 | la **stessa voce V2** (stessi parametri, Codec2 3200, stessi pacchetti) su una **frequenza comune** (`VFREQD`), simplex, senza shift; **cambio a caldo, senza riavvio**; lettera **D** |
| ~~Range e Messaggio della v2~~ | **tolti** | Range → Voce diretta V3 (Alte prestazioni); Messaggio → messaggio vocale V3 |
| Parità XOR, sessione per PTT, CAD prima di trasmettere, turno massimo | `VoiceNode` | invariati |
| Posizione nel pacchetto START | `Host::setPosition` | **sempre trasmessa** (GPS, telefono o locatore fisso `LOC`), regola del progetto |
| Ripetitori e nodi V2 (shift, flag `RELAYED`, identificativo «ID») | `VoiceNode` | invariati; shift con `VSHIFT kHz` |
| Messaggio vocale e testi V2 in casella | `VoiceNode`, schermate «MESSAGGIO», «TESTO» | **la lettura a pagine dei testi lunghi non c'è**: si vedono le prime due righe e la seriale |
| Volume (1-10), tono di conferma | tasto volume breve | |
| Stato voce/dati al telefono | evento BLE `E_RADIO` ([ble-telefono.md](ble-telefono.md)) | la pagina e l'app mostrano se la radio è sulla voce o sui dati |
| Menu a bordo | volume lungo (2 s) | **Modo Standard** (voce V2), **Dati V3 (ascolto)**, **Voce diretta** (sottomenu **Diretta standard**, Alte prestazioni «presto», Alta qualità «presto»), Wi-Fi, Potenza, GPS, Informazioni |
| Dati V3 (immagini dal telefono, testi, gruppo) | `Station` | a comando, vedi sopra |
| Comandi seriali della voce | `Host::command` | `VFREQ MHz` (Standard), `VFREQD MHz` (diretta standard), `VSHIFT kHz`, `VOL n`, `VMIC dB`, `VSTATO` |

**Non incluso (rispetto al firmware V2 completo):** profili Range, Messaggio e Diretta, prova di collegamento e prova di potenza, escursione MeshCom, «Invia testo» e comandi SYSOP V2 dal menu, ruoli ripetitore e nodo, pagina di configurazione Wi-Fi della v2 (si usa quella del V3), registrazione `CFG REC`. I testi V3 predeterminati (`TEXT`/`SENDTEXT`) restano quelli del V3 e usano il canale dati.

## 3b. La Voce diretta: tre modi, a cosa servono
| Sottomenu | A chi serve | Come funziona | Stato |
|---|---|---|---|
| **Diretta standard** | **tutti i partecipanti di un QSO a breve o brevissima distanza, anche n utenti** (tecnicamente infiniti): chi si sente **deve** sentire la voce | la **V2 tal quale** su una frequenza comune, simplex, broadcast con CAD; compatibile con ogni scheda V2 sulla stessa frequenza; **è l'unico modo sicuro, provato ampiamente sul campo** | **c'è** nel firmware (compilato, non provato con la V3) |
| **Alte prestazioni** | comunicazioni **punto-punto** ad alte prestazioni o **a lunga distanza** | negoziazione a R10 e modi 3200 a R5, 1200 a R7, 700C a R8 ([voce-diretta-portata.md](voce-diretta-portata.md)) | solo Python e menu «presto» |
| **Alta qualità** | **nodi casalinghi a cortissima distanza** (20-30 m al massimo, segnali a fondo scala) | **G.711 a 64 kbit/s in FSK** (R0/R1): a 20-30 m il margine è enorme, la qualità sale | solo Python e menu «presto»; manca il codec |

La Diretta standard e gli altri due non sono equivalenti: la prima è **per molti** (tutti ascoltano con certezza), gli altri due sono **per due stazioni** che negoziano il modo. Il 2,4 GHz resta nella scala dei modi ma **non nel menu** (spento fino alle misure). **Si mette un punto:** in futuro si potranno aggiungere altri modi diretti dentro questo menu. **I nodi in altura** con più copertura resteranno probabilmente in LoRa, **i nodi casalinghi** a cortissima distanza probabilmente in FSK con G.711: si deciderà con le prove sul campo. Poi si lavorerà al **reflector** per la compatibilità piena con il V3.

## 3c. Dalla voce ai dati con una richiesta in voce (decisione del 03/12/2026)
Per restare in voce e passare ai dati V3 solo se il destinatario è d'accordo, **prima dell'invio** il mittente manda sul canale della voce Standard un **testo V2** (un normale messaggio V2: le schede V2 sulla frequenza lo mostrano come testo e lo ignorano, **la V2 non cambia**). Il formato è fisso ([data_request.h](../firmware/v3/src/data_request.h)):
| Messaggio | Testo | Chi lo manda |
|---|---|---|
| Richiesta | `V3 IU5HJU>IK5XYZ IMG 38KB` (tipo TXT, FILE o IMG; dimensione in B o KB) | il mittente, appena prima di trasmettere i dati |
| Risposta | `V3 IK5XYZ>IU5HJU SI` oppure `NO` | il destinatario, con i tasti |
| Avviso CQ | `V3 IU5HJU>CQ IMG 38KB 20S` | il mittente di un invio a tutti |
- **Tasti:** **PTT = SI**, **volume = NO** (sul display: «DATI V3? IK5XYZ: IMG 38KB, PTT=SI VOL=NO 18s»). Due bip all'arrivo. La richiesta resta aperta 20 s.
- **SI:** la risposta parte in voce, la radio del destinatario passa sui dati e ascolta (due minuti); il mittente vede il SI e passa ai dati. **NO** o **nessuna risposta in 20 s:** l'invio **non parte**, il telefono riceve il motivo (E_DIAG 102 «il destinatario ha risposto NO» o 103 «nessuna risposta»).
- **CQ (nessun nominativo):** nessun dialogo. Avviso in voce, poi dopo 20 s si passa ai dati; chi vuole ricevere preme **PTT = SI** (la sua radio va sui dati) o volume = NO (ignora).
- **Radio già sui dati** (invio precedente o «Dati V3»): nessun dialogo, l'invio parte subito.
- I testi del dialogo **non restano in casella**: la scheda li cancella con l'interfaccia pubblica della v2 (un clic apre, la pressione seguente chiude), **senza modificare la v2**.
- **Prove sul PC:** `test_data_request` (34 controlli: formato, malformati, mittente con SI/NO/nessuna risposta/CQ, destinatario) e le schermate in `test_display`. **Non provato su schede**: va verificato che un testo V2 di una V3 si legga su una scheda V2, i tempi della risposta in voce e il passaggio del destinatario ai dati prima dell'HELLO del mittente (che ritenta).

## 4. Il display
Schermate della v2 ([display.md della v2](../third_party/VoLoRa-v2/docs/display.md)) nel modello del V3 (`display_model.h`, `buildVox`, 126 controlli in `tests/test_display.cpp`):
```
A riposo                     Ricevo (RX)                  Trasmetto (TX)
| IU5HJU 433.475MHz     |S  | IU5HJU 433.475MHz     |S   | IU5HJU 433.475MHz     |S
| ASCOLTO     (grande)  |   | RX IZ5FSN   (grande)  |    | TX IU5HJU   (grande)  |
| Premi PTT per parlare |   | RSSI -97  SNR 7.5     |    | Trasmissione 12/30 s  |
| V2 10dBm  Pos JN53ab  |   | Distanza 12.3km       |    |                       |
| Vol 5/10 (Batt=4.12V) |   | Vol 5/10 (Batt=4.12V) |    | Vol 5/10 (Batt=4.12V) |

Dopo una ricezione           Radio sui dati (attesa)      Invio dati V3
| ASCOLTO     (grande)  |   | DATI V3     (grande)  |    | INVIO       (grande)  |
| Ultimo IZ5FSN 12.3km  |   | V2 non in ascolto     |    | Invio immagine 40%    |
| persi 3  recup. 2     |   | R10  PTT = voce       |    | [barra ######      ]  |
```
- **Lettera in alto a destra:** **S** (Modo Standard), **D** (Diretta standard e, in futuro, gli altri modi diretti); con BOOST o IOF MODE **B** e **I** (livello a rischio).
- **Volume** vero (`Vol n/10`); il segnaposto resta nel firmware senza voce.
- **Riga libera a riposo:** `V2 <dBm>  Pos <locatore>` (o `GPS nsat`): è lo spazio che la scelta B riserva al V3.
- «Ultimo … via RPT» (da ripetitore), «Ultimo … ID» (identificativo del ripetitore), avvisi `STAI RICEVENDO`, `CANALE OCCUPATO`, `LIMITE 30 s`, `IMPOSTA NOMINATIVO`, `DATI V3 IN CORSO` sulla riga 38.
- Con il telefono non collegato **la voce ha la precedenza** sullo schermo di collegamento: lo schermo del codice Bluetooth compare solo con i dati V3 in corso o senza voce.

## 5. Come si compila e si installa
```bash
cd firmware/v3
git submodule update --init            # il codice della v2
pio run -e mobile_voce_t3              # oppure mobile_voce_tbeam1262, mobile_voce_tbeam1278
```
**Dalla pagina web** ([firmware-v3.html](../site/firmware-v3.html), pubblicata dalla CI su GitHub Pages) i tre firmware si installano dal gruppo **«SPERIMENTALI: voce V2 + dati V3 (mai provati su schede)»**. Il firmware **`mobile_*` senza voce resta com'è** e resta il **riferimento per le prove dell'invio delle immagini**: non l'ho sostituito con quello con la voce. Il codice delle immagini non è stato toccato (le aggiunte successive al firmware che hai provato sono i testi, i comandi `PPGROUP`/`PPRELAY`/`PPD`, il menu «Voce diretta» «presto», e nulla di questo cambia l'invio delle immagini), ma **il binario `mobile_*` della pagina viene ricompilato dal ramo principale a ogni push**, quindi **non è byte per byte quello che hai provato**: se serve un riferimento congelato, si pubblica quello di un commit preciso.

La CI compila le tre schede a ogni push (job «Firmware V3 mobile … con VOCE V2»); i binari sono negli artefatti `firmware-v3-mobile_voce_*` (quattro file: bootloader, partizioni, firmware, boot_app0; le impostazioni NVS restano). Partizione `huge_app` (3 MB). **Servono i moduli audio della v2** (INMP441 e MAX98357A, [pinout della v2](../third_party/VoLoRa-v2/docs/pinout.md), [verifica-hardware-audio](../third_party/VoLoRa-v2/docs/verifica-hardware-audio.md)) e il PTT esterno sulla T3 (GPIO0 verso massa).

## 6. Rischi noti (da chiudere con la prova)
1. **Heap a runtime** (NimBLE + Station + Codec2 + audio): non misurato. Se manca, la voce non parte (`ERRORE: la voce V2 non parte`) e la scheda resta con i soli dati.
2. **Tempo di commutazione** voce ↔ dati: ogni cambio rifà il reset e la configurazione del chip (decine di millisecondi); la **durata reale** e l'effetto su una frase V2 in arrivo non sono misurati. La voce non viene mai interrotta (i dati aspettano), ma un invio dal telefono può aspettare la fine di una conversazione.
3. **Due oggetti sulla stessa radio** (`RadioLora` della v2 e `BoardRadio` del V3): ciascuno rifà l'inizializzazione completa a ogni cambio, quindi non ereditano stato l'uno dall'altro; l'interrupt DIO è riassegnato a ogni cambio. Da verificare che nessun interrupt vecchio resti armato.
4. **Potenza:** la voce usa la potenza di base del V3 (`POWER`/menu); BOOST e IOF MODE non si applicano alla voce.
5. **La frequenza di partenza dei dati V3 è 433,475 MHz** (decisione del 03/12/2026), la stessa della voce V2: sono due impostazioni separate (`FREQ` per i dati, `VFREQ` per la voce) con lo stesso valore di partenza. Cambiano **i parametri radio** (V2: SF7/BW250, sync 0x4C; V3: R10 a LoRa 125 kHz/SF12, sync 0x5D, o gli altri gradini): una scheda V2 non decodifica i frame V3, ma un trasferimento V3 occupa la stessa frequenza.
6. **Ricezione dei dati a scheda ferma sulla voce:** chi manda un'immagine a una scheda che sta ascoltando la voce **non viene sentito**. Il destinatario deve aver scelto «Dati V3 (ascolto)» (o avere un invio in corso). È la conseguenza della scelta «voce di base»; l'alternativa dell'ascolto a turni resta aperta.

## 6b. Primo guasto trovato in prova (04/12/2026): riavvio continuo con il nominativo impostato
Prima prova su una T3: **dopo `CALL IZ5FSN` la scheda si riavvia di continuo** con «A stack overflow in task loopTask» subito dopo «display OLED trovato». Causa probabile: con un nominativo impostato `setup()` avvia la voce (Codec2, I2S, impostazioni della v2) e lo **stack del loopTask (8 KB di base)** non basta; senza nominativo la voce non parte e la scheda funziona. **Correzione:** lo stack del loopTask nei firmware con la voce passa a **12 KB**; le impostazioni della v2 (circa 2 KB) non sono più copiate sullo stack. All'avvio la seriale stampa `stack libero minimo del loopTask`. **Se la scheda è già in questo stato:** si installa il firmware corretto (oppure il `mobile_*` senza voce); il nominativo resta salvato. **Non verificato su scheda.**

## 6c. Secondo guasto in prova (04/12/2026): memoria esaurita sulla T3
Dopo la correzione dello stack la T3 stampa **`i2s_alloc_dma_buffer … Error malloc dma buffer`**, «la voce V2 non parte», **`heap libero dopo la voce V2: 19264 byte`** (stack libero minimo del loopTask 2620 byte: lo stack ora basta), e subito dopo **`phy_init: failed to allocate memory for RF calibration data` e abort()**: il Bluetooth, inizializzato dopo la voce, non trova memoria e la scheda si riavvia di continuo. **Causa: la RAM.** La T3 non ha PSRAM; il V3 con Station, ponte, Bluetooth e Wi-Fi occupa già la maggior parte dell'heap, e la voce (Codec2 con il suo registro da 9,6 KB, audio I2S con i buffer DMA, VoiceNode con la casella da 12 KB) ne vuole circa 100 KB. Inoltre una voce non partita lasciava la memoria allocata.
**Correzioni:** (1) **la Station occupa 5,6 KB invece di 27**: il motore del ping-pong (9 KB) e il mittente (12 KB) si allocano solo quando servono (vale per tutti i firmware); (2) **la voce parte dopo il Bluetooth**, che ha bisogno di blocchi grandi; (3) **la voce parte solo se l'heap libero è almeno 100 KB** (stima), altrimenti salta con il messaggio «MEMORIA INSUFFICIENTE» e la scheda resta con i soli dati V3, **senza ciclo di riavvii**; (4) se Codec2 o l'audio non partono si libera tutto; (5) la seriale stampa l'heap a ogni passo: `[avvio] heap libero dopo la Station / dopo il Bluetooth`, `[voce] heap libero … dopo Codec2 / dopo l'audio / a voce pronta (usati N)`. **Se i 100 KB non ci sono sulla T3**, le strade sono togliere il Bluetooth dal firmware con voce (il telefono via Wi-Fi) o ridurre altro: da decidere con i numeri veri. **Non verificato su scheda.**

## 6d. Misure della memoria sulla T3 (04/12/2026, prima prova dopo lo snellimento)
Heap libero in avvio: **165 080 byte dopo la Station, 144 420 dopo il Bluetooth, 142 916 all'ingresso della voce.** Poi **dopo Codec2 101 860 (costa 41 KB)** e **dopo l'audio 26 812 (costa 75 KB)**; la scheda abortisce quando alloca il **VoiceNode (50 KB: `sizeof` = 50 280, dentro ci sono 29 KB di `RxStream`)**. **La voce V2 chiede circa 167 KB; ne restano 143: mancano circa 25 KB**, e per ricevere le immagini ne servono altri (buffer di ricezione da 32 KB nella RAM statica, mittente da 12 KB sullo heap). **Correzione immediata:** la soglia della voce passa a 170 KB (misurata): sulla T3 la voce **salta** con «MEMORIA INSUFFICIENTE» e la scheda resta con i soli dati V3, senza riavvii. **Per far stare la voce servono scelte** (vedi la domanda posta all'autore): tutto il codice della voce è della v2 e non si modifica.

## 6e. DUE MODI: Voce e Dati, con riavvio (decisione del 04/12/2026)
Con le misure del §6d la voce V2 (167 KB) e le immagini (buffer di ricezione da 34 KB, mittente da 12 KB) **non stanno insieme** nella RAM del T3. Scelta dell'autore: **due modi nello stesso firmware, con riavvio** (come la v2 per la sua pagina di configurazione):
| | **Modo Dati** (di base) | **Modo Voce** |
|---|---|---|
| Voce V2 (PTT, Codec2, Standard e Diretta standard) | spenta | **attiva** |
| Immagini dal telefono e dalla radio | **sì** (buffer da 34 KB sullo heap) | **no**: il telefono riceve **ERR_MODE (10)**, la radio non accetta oggetti |
| Testi (C_TEXT_SEND), registro, Sysop dall'app | testi e registro; Sysop **no** (serve la voce) | **sì** (il testo usa il canale dati per un attimo e torna alla voce dopo 20 s) |
| Bluetooth con il telefono | sì | sì |
- **Cambio:** voce di menu **«Passa alla VOCE (riavvio)» / «Passa ai DATI (riavvio)»** o comando seriale `MODO VOCE` / `MODO DATI`; il modo si salva (`vmodo`) e vale dopo il riavvio. **Di base si parte in modo Dati** (come il firmware senza voce).
- **Telefono:** `E_RADIO` ha il modo **3 = modo Dati (voce spenta)**; la pagina lo dice e spiega come passare alla voce; in modo Voce dice che le immagini non ci sono.
- **Memoria in modo Voce:** libera circa 183 KB all'ingresso della voce (143 KB di prima + 34 KB di buffer + 6 KB della coda del Bluetooth): la soglia di 170 KB passa. **Non provato su scheda:** resta da verificare quanta memoria resta dopo la voce (la riga `[voce] heap libero a voce pronta`).
- La **richiesta in voce prima dei dati** (§3c) è collegata al riavvio dal 05/12/2026: vedi §6i.

## 7. Piano di prova su schede (nuove prove P20-P25, [piano-prove-schede-v3.md](piano-prove-schede-v3.md))
| # | Prova | Schede | Criterio |
|---|---|---|---|
| P20 | **Avvio**: il firmware parte, display, heap, `VSTATO` | 1 | `[voce] V2 pronta`, heap libero stampato, schermata «ASCOLTO» con lettera S |
| P21 | **Audio**: microfono e altoparlante (livelli in seriale con PTT) | 1 | stessi valori della v2 (docs della v2 sulla verifica audio) |
| P22 | **Voce V3 → V2**: PTT sulla V3, ascolto su una scheda V2 Standard | 1 V3 + 1 V2 | voce intelligibile, nominativo e RSSI sul display V2 |
| P23 | **Voce V2 → V3**: PTT sulla V2, ascolto sulla V3 | 1 V3 + 1 V2 | voce intelligibile, `RX nominativo`, `persi/recup.` sul display V3 |
| P24 | **Via ripetitore V2**: flag `RELAYED`, «Ultimo … via RPT», identificativo «ID» | 1 V3 + ripetitore V2 | come una scheda V2 |
| P25 | **Voce ↔ dati**: durante un invio dal telefono premere il PTT; durante una frase V2 chiedere un invio; dopo 20 s la radio torna sulla voce | 2 V3 | nessun blocco; tempi dei cambi misurati; frame V3 persi e frasi V2 interrotte contati |
Ordine consigliato: P20 → P21 → P23 → P22 → P25. **Nessuna di queste prove è stata fatta.**

## 8. Cosa resta da fare
- Le prove P20-P25, la misura dell'heap e dei tempi di commutazione.
- **Ascolto a turni** (opzione scartata per ora) o un avviso a chi manda dati a una scheda sulla voce.
- **Voce diretta V3 e messaggio vocale V3** al posto dei profili tolti (menu pronto, codec e frame no).
- Lettura a pagine dei testi lunghi, prova di collegamento e prova di potenza della v2.
- Voce diretta V3 (modo S, lunga portata, alta qualità G.711): il menu c'è, il codec e i frame no ([voce-diretta-portata.md](voce-diretta-portata.md)).
- Heltec WiFi LoRa 32 V3 con la voce (la v2 non ha mai avuto quell'audio).


### 6f. Prima prova con la voce partita su T3 (04/12/2026)

Dopo le correzioni sulla RAM la T3 in modo Voce **avvia la voce V2**: `[voce] V2 pronta: profilo Standard, 433.475 MHz, SF7 BW250, 17 dBm`, heap libero a voce pronta 22 700 byte (usati 168 228). **I toni dei tasti si ascoltano**: audio I2S e amplificatore funzionano. Cosa è servito: VoiceNode e oggetto audio riservati per primi (blocchi unici da 50 e 44 KB), audio avviato **prima** di Codec2 con un blocco da 36 KB tenuto fermo per Codec2 (dopo Codec2 non restava un blocco da 8 KB per lo stack del task del microfono), slot del ponte ridotti a uno in modo Voce (circa 7 KB). Una parte dell'heap (un blocco da circa 17 KB) risulta libera ma non utilizzabile dalle allocazioni normali: ipotesi, non verificata.

**Primo PTT: panic «Stack canary watchpoint triggered (loopTask)».** Lo stack da 12 KB basta per l'avvio (minimo libero 2,3-2,6 KB) ma non per la trasmissione. **Prima correzione:** stack del loopTask a 20 KB. **Effetto misurato:** con 8 KB di heap in meno Codec2 non parte più (`ALLOCAZIONE FALLITA: 4360 byte` in `nlp_create`; con 65,8 KB liberi dopo il rilascio del blocco per Codec2 parte, con 57,6 no). **Correzione attuale:** stack a **16 KB**, coda del Bluetooth da 24 a 12 posti (3 KB) e registro di prova da 6 a 3 KB, solo nei firmware con voce: circa 10 KB in più sull'heap rispetto alla prova fallita. **Non verificato su scheda** (né se 16 KB bastano al PTT, né se la soglia di Codec2 è rispettata). Non provati: trasmissione e ricezione in aria con una scheda V2, Diretta standard, cambio profilo.

**Seconda prova (16 KB di stack, coda 12, registro 3 KB):** Codec2 parte (67,8 KB liberi dopo il rilascio del blocco per Codec2, 24,7 KB a voce pronta, stack libero minimo all'avvio 6,6 KB) ma il PTT dà ancora «Stack canary watchpoint triggered (loopTask)». Il backtrace mostra **tre frame consecutivi da circa 4,1 KB** (la codifica Codec2 dentro il loopTask) e più di 16,2 KB di stack usati al momento del panic. **Correzione:** stack a **20 KB**; l'heap dopo il rilascio del blocco per Codec2 scende a circa 63,8 KB, sopra la soglia misurata (circa 58,5 KB: con 57,6 Codec2 non parte, con 65,8 e 67,8 sì). **Non verificato su scheda.**

**Terza prova (stack 20 KB), PTT e Bluetooth in modo Voce (04/12/2026).** Con 20 KB di stack e le riduzioni sulla RAM **la voce V2 parte e il PTT funziona** (l'autore: «la voce funziona correttamente»), i bip dei tasti si sentono, la scheda **riceve i beacon del nodo V2**, il telefono si collega e si accoppia in modo Voce. Resta da provare sul campo il resto. **Scoperta:** il comando `LOG` in modo Voce provoca `ALLOCAZIONE FALLITA: 3080 byte` (il buffer temporaneo del registro, `kBytes + 8`): dei circa 20 KB di heap libero, un blocco da circa 17 KB non è utilizzabile dalle allocazioni normali, quindi l'heap utile è di pochi KB. **Correzione:** il registro si legge direttamente dall'anello (`TestLog::size`/`copy`), senza buffer temporaneo, sia per `LOG` sia per `C_LOG`. **Il margine di memoria in modo Voce resta di pochi KB:** ogni nuova allocazione grande può fallire; il Bluetooth più leggero (NimBLE ridotto) è il passo successivo se serve altra RAM.

**NimBLE alleggerito (04/12/2026, richiesta dell'autore).** Nei tre ambienti `mobile_voce_*` si compila NimBLE-Arduino 1.4.2 con `CONFIG_BT_NIMBLE_MAX_CONNECTIONS=1` (un solo telefono invece di 3), `CONFIG_BT_NIMBLE_MSYS1_BLOCK_COUNT=8` (buffer dei pacchetti 8 invece di 12) e senza i ruoli centrale e osservatore (la scheda è solo periferica). Le opzioni sono quelle che `nimconfig.h` della 1.4.2 permette di cambiare da riga di comando; i buffer ACL e HCI e lo stack dell'host (4 KB) sono fissi nella libreria e non si toccano. **Guadagno atteso: pochi KB** (la parte più pesante, circa 20 KB, è il controller Bluetooth precompilato dell'ESP32, che non si configura da qui): si misura dalla riga `[avvio] heap libero dopo il Bluetooth` (190 336 byte prima). **Effetto collaterale:** un solo telefono alla volta. **Non provato su scheda.**


### 6g. Cosa è PROVATO su scheda (T3 V1.6.1 SX1278, 04/12/2026, firmware `6d7d115`)

**Provato dall'autore con una T3 e il nodo V2 esistente:**
- avvio della voce V2 in modo Voce con 24 632 byte di heap residuo (stack del loopTask 20 KB, NimBLE con una connessione, coda del ponte a 12 posti, registro da 3 KB);
- **trasmissione in voce con il PTT: il nodo V2 ha sentito** (voce V2 Standard immutata, compatibile con l'infrastruttura);
- PTT con e senza il telefono collegato, nessun panic;
- ricezione dei beacon del nodo V2, bip dei tasti, menù con VOL e PTT;
- Bluetooth cifrato in modo Voce; passaggio fra modo Dati e modo Voce con riavvio (`MODO VOCE`);
- registro della scheda con gli eventi della voce (`voce V2 pronta`, `trasmissione iniziata/finita`, `beacon ricevuto da ...`).

**NON provato su scheda:** ricezione di una conversazione vera, ripetitore, Diretta standard, Alte prestazioni, Alta qualità G.711 (non esiste nel firmware), T-Beam (SX1262/SX1278), cambio di profilo a caldo, immagini in modo Dati con questo firmware, fasi dell'invio su OLED e app, Sysop dall'app. Il margine di memoria in modo Voce resta di pochi KB.

## 6h. Menu a bordo: modo Voce e modo Dati (05/12/2026)

La logica del menu sta in `firmware/v3/src/menu_v3.h` (provata sul PC da `tests/test_menu_v3.cpp`, 543 controlli); `main_mobile.cpp` esegue solo l'esito. Tasti come nella v2: volume lungo (2 s) a scheda ferma apre il menu, PTT breve = voce successiva, volume breve = conferma, volume lungo o 10 s fermi = esce. Il menu non si apre (e si chiude) se la scheda sta trasmettendo o ricevendo.

| Modo | Voci |
|---|---|
| Voce | Modo Standard, Passa ai DATI, Voce diretta (sottomenu: Diretta standard, Indietro), Potenza, GPS (T-Beam), Informazioni |
| Dati | Passa alla VOCE, Potenza, GPS (T-Beam), Informazioni |
| Voce, ma la voce V2 non è partita (senza nominativo) | Passa ai DATI, Potenza, GPS, Informazioni |

Cambiamenti:
- **Conferma del cambio di modo.** «Passa ai DATI/alla VOCE» apre «No, resto in …» (voce di partenza) e «Si, riavvia: …»: un tocco sbagliato non interrompe più la conversazione con un riavvio. Volume lungo o 10 s fermi annullano.
- **Avviso prima del riavvio.** «RIAVVIO IN DATI…/VOCE…» si disegna davvero sul display prima del riavvio (prima l'avviso veniva impostato ma il riavvio arrivava prima del ridisegno).
- **Etichette.** «Passa alla VOCE (riavvio)» (25 caratteri) e «Passa ai DATI (riavvio)» erano tagliate dalle 21 colonne del display (con «* »: 19 utili); ora tutte le etichette stanno in 19 caratteri (controllato per ogni combinazione).
- **Modo Dati.** Le voci della voce V2 («Modo Standard», «Voce diretta») non compaiono più (non facevano nulla); lo schermo a riposo scrive «DATI - telefono ok» e «Informazioni» riporta «Modo VOCE (voce V2)» o «Modo DATI (immagini)».
- **Errore trovato dalle prove.** Con la diretta standard attiva «Voce diretta» è la voce in uso e la conferma la chiudeva senza aprire il sottomenu, quindi non si poteva più tornare a «Modo Standard» da lì; ora il sottomenu si apre.
- I segnali acustici valgono anche nei sottomenu.

**Provato sul PC:** tutte le voci in modo Voce e Dati, sottomenu, conferma, annullamenti, scheda occupata, etichette nei 19 caratteri, disegno dell'OLED. **Non provato su schede vere:** i tasti reali, i bip, l'effetto di ogni voce sulla radio e sulla voce V2 (potenza, GPS, diretta standard, riavvio).

## 6i. Richiesta di dati in voce con riavvio in modo Dati (05/12/2026)

Dall'app, in modo Voce, **«Invia»** con un'immagine, un file o un testo lungo non dà più errore: la scheda chiede al destinatario con un testo V2 (`V3 IU5HJU>IK5PWR IMG 38KB`, [data_request.h](../firmware/v3/src/data_request.h)) e l'invio parte solo se il destinatario accetta.

Sequenza (decisioni dell'autore del 05/12/2026):
1. **Mittente, in voce:** C_BEGIN dal telefono → la scheda risponde `ERR_ASKING` (11: non è un errore, il telefono aspetta) e manda la richiesta in voce.
2. **Destinatario, in voce:** sul display «DATI V3?» con nominativo e tipo; **PTT = SÌ, volume = NO**, 20 s. Con **SÌ la risposta (`SI`) va in aria e subito dopo la scheda si riavvia in modo Dati** («RIAVVIO IN DATI...» sul display). Con NO resta in voce.
3. **Mittente:** risposta SÌ → si riavvia in modo Dati; NO → `ERR_ASK_NO` (12) al telefono; nessuna risposta in 20 s (o canale occupato per 10 s) → `ERR_ASK_TIMEOUT` (13).
4. **Telefono:** il Bluetooth cade per il riavvio, l'app si ricollega da sola; quando arriva `E_RADIO` modo Dati (3) rimanda il C_BEGIN con lo stesso oggetto (dopo la posizione) e l'invio parte. Se per 2 minuti non succede niente, la pagina lo dice.
5. **Ritorno alla voce:** il modo Dati aperto da una richiesta si chiude da solo dopo **5 minuti senza trasmettere né ricevere** ([mode_handoff.h](../firmware/v3/src/mode_handoff.h)); **a comando** si torna subito con «Passa alla VOCE» dal menu o `MODO VOCE`. Un modo Dati scelto a mano non torna da solo.
- **CQ** (destinatario «CQ»): la richiesta è un avviso a tutti; chi lo riceve risponde SÌ o NO con i tasti (nessuna risposta in aria) e con SÌ passa ai Dati; il mittente passa ai Dati dopo i 20 s dell'avviso.
- Errori nuovi del ponte Bluetooth: `ERR_ASKING` 11, `ERR_ASK_NO` 12, `ERR_ASK_TIMEOUT` 13 (`ble_bridge.h`).

**Provato sul PC:** il ponte (gancio della richiesta, esiti, rifiuti per oggetti non validi: `tests/test_live.cpp`), il ritorno dopo 5 minuti (`tests/test_handoff.cpp`), la logica della richiesta e della risposta (`tests/test_data_request.cpp`, già c'era), la pagina del telefono con il Bluetooth che cade e riparte (`tests/page/run_telefono.js`, anche nell'app). **Non provato su schede vere:** il testo V2 in aria, i tasti PTT/volume al «DATI V3?», i due riavvii e il tempo che servono (il destinatario deve essere in modo Dati prima che il mittente finisca la ricerca), la riconnessione del telefono. Il destinatario che ha risposto SÌ ma non ha il modo Dati pronto in tempo: il mittente cerca con HELLO per il tempo di ricerca normale (docs/negoziazione-fsk.md).

## 6j. Accordo in voce per la voce diretta (05/12/2026)

Lo stesso dialogo della richiesta di dati (§6i) vale per passare alla **voce diretta**: due o più stazioni in modo Voce che parlano attraverso i nodi (o in diretta) si accordano a voce e poi **passano insieme**. Testi V2 normali ([data_request.h](../firmware/v3/src/data_request.h)):

| Richiesta | Testo | Cosa succede dopo il SÌ | Riavvio |
|---|---|---|---|
| Diretta standard (Modo S) | `V3 IU5HJU>IK5PWR DIR 433.600` (a tutti: `V3 IU5HJU>CQ DIR 433.600 20S`) | le due schede passano **a caldo** alla stessa voce V2 sulla **frequenza della richiesta** (quella `VFREQD` di chi chiede, 400-480 MHz; non viene salvata), simplex, lettera D | **no** (decisione dell'autore: basta riconfigurare la radio) |
| Voce diretta V3 a scalini | `V3 IU5HJU>IK5PWR VOX` | le due schede si riavviano nel **terzo modo, Voce V3** (§6l): chi ha chiesto chiama, chi ha risposto aspetta | **sì** (decisione dell'autore: modo con riavvio come i Dati) |

- **Come si avvia:** dal menu, Voce diretta → **«Chiedi diretta»** (all'ultima stazione ascoltata: se nessuna, «NESSUNO ASCOLTATO») oppure **«Diretta a tutti»** (CQ); «Diretta standard» resta il passaggio immediato senza chiedere, per chi si è già accordato a voce. «Alte prestazioni» chiede in voce la voce diretta V3 (§6l); «Alta qualità» resta «presto».
- **Chi riceve:** «DIRETTA?» (o «CQ DIRETTA») con il nominativo; PTT = SÌ, volume = NO, 20 s. Con SÌ la risposta va in aria e poi passa alla diretta; con NO resta com'è.
- **Ritorno:** **solo a comando** con «Modo Standard» dal menu (decisione dell'autore del 05/12/2026; il ritorno automatico dopo un po' senza voce è stato scartato). Tornando a Standard si rimette la `VFREQD` salvata. Attenzione: una stazione lasciata in diretta non sente i nodi.
- **Destinatario dal menu:** ultima stazione ascoltata o tutti (decisione del 05/12/2026): dall'OLED non si scrive un nominativo.
- Il passaggio dei **dati V3** (§6i) usa lo stesso meccanismo ed è l'unico con riavvio oggi.

**Provato sul PC:** messaggi, risposte, CQ e i controlli «è un testo V2 valido, al massimo 64 caratteri anche con nominativi lunghi» (`tests/test_data_request.cpp`, 205 controlli), voci del menu (`tests/test_menu_v3.cpp`), passaggio attraverso il reflector (vedi [reflector-v3.md](reflector-v3.md), punto 11). **Non provato su schede vere:** tutto il resto (testi in aria, tasti, il passaggio a caldo delle due schede e il suo tempo, il ritorno dopo 5 minuti).

## 6k. Heltec WiFi LoRa 32 V3 con voce V2 + dati V3 (05/12/2026): MAI PROVATA, CERCASI VOLONTARI

L'ambiente `mobile_voce_heltec_v3` (ESP32-S3, SX1262, OLED a bordo, senza GPS) è tornato nella pagina di installazione, **allineato al modo misto** (Voce V2 + Dati V3 con riavvio, menu, richiesta in voce). **Nessuna prova su scheda: servono volontari.**

Cosa è stato fatto perché la voce V2 giri sulla Heltec senza toccare la v2:
- la v2 ha solo le mappe dei pin di T3 e T-Beam: `firmware/v3/lib/v2src_heltec/` ha la **mappa dei pin della Heltec** (`board_pins_heltec_v3.h`) e collegamenti ai file della v2;
- la radio della voce V2 è una **copia di `radio_lora.cpp`** (generata da `tools/gen_heltec_v2src.py`, controllata da `tests/sim/test_heltec_v2src.py`: a parte 6 righe è identica alla v2) che rimette **DIO2 come interruttore d'antenna** dopo ogni `begin` (il reset del chip lo cancella); tensione del TCXO 1,8 V con `-DLCR_TCXO_VOLTAGE=1.8f`.

**Da confermare sulla scheda** (i volontari possono dirlo con il registro seriale e una foto del cablaggio):
1. **Piedini audio**, scelti a tavolino fra quelli liberi del connettore: microfono INMP441 SCK **GPIO4**, WS **GPIO5**, SD **GPIO6**; amplificatore MAX98357A DIN **GPIO7**, SD **GPIO3**; volume (facoltativo) fra **GPIO2** e massa; PTT = tasto **PRG (GPIO0)**.
2. Tensione del TCXO (1,8 V) e interruttore d'antenna sul DIO2: se la radio non parte o non trasmette, sono i primi sospetti.
3. Lettura della batteria (GPIO1, partitore 4,9, abilitazione GPIO37): non nel repository Heltec letto.
4. Memoria libera con la voce attiva (la riga `[voce] heap libero a voce pronta` e quelle `[avvio]`): l'ESP32-S3 ha più RAM del T3, ma non misurata.
5. Il resto come per la T3: modo Dati e modo Voce, menu, richiesta di dati in voce con riavvio.

**Decisioni dell'autore del 05/12/2026 su questo punto:** destinatario = ultimo ascoltato o tutti; la richiesta di diretta **porta la frequenza**; ritorno a Standard **solo a comando**; la **voce diretta V3 sarà un terzo modo con riavvio** (Voce V2, Dati V3, Voce V3: tre modi separati, ognuno con la sua RAM, con conferma del cambio come per i dati). Il terzo modo non è ancora nel firmware (`kVoiceV3Available` = false in `mode_handoff.h`): quando ci sarà, `vmodo` passerà da booleano a tre valori e il menu «Passa a …» offrirà i due modi diversi da quello in uso.

## 6l. Voce diretta V3: il terzo modo (05/12/2026)

**Stato: scritta e provata sul PC, compilata dalla CI, MAI PROVATA SU UNA SCHEDA.** I modi sono tre, ognuno con la sua RAM, e si passa dall'uno all'altro con riavvio e conferma: **Dati V3** (immagini e testi), **Voce V2** (la voce di sempre, 3200, PTT, nodi) e **Voce V3** (voce diretta fra due mobili, modi lenti per la portata). Da ognuno il menu offre gli altri due («Passa ai DATI», «Passa alla VOCE», «Passa a VOCE V3»); `MODO DATI|VOCE|VOCE3` sulla seriale.

**Cos'è:** due mobili V3 sulla stessa frequenza dati si parlano a turni (PTT) con la voce Codec2 sulla scala **3200 a R5, 1200 a R7, 700C a R8** (pacchetti da 0,48 s: 196, 76 e 46 byte, occupazione 33, 47 e 64 %), con la portata che cresce di circa 1,8-2,9 volte contro la V2 ([voce-diretta-portata.md](voce-diretta-portata.md)). La **V2 non è in ascolto** in questo modo. Verso nodi e ripetitori resta la V2: la voce V3 è solo fra due mobili.

**Come si avvia**
1. **Dal menu in modo Voce V2:** Voce diretta → **«Alte prestazioni»** chiede in voce (testo V2 `V3 A>B VOX`, §6j) all'ultima stazione ascoltata; se risponde SÌ (PTT) **tutte e due si riavviano nel modo Voce V3**: chi ha chiesto **chiama** appena riparte, chi ha risposto **aspetta**.
2. **A mano:** «Passa a VOCE V3» su entrambe, poi su una **«Chiama \<ultimo\>»** (menu) oppure `VCALL <nominativo>` (seriale).
3. **Sessione** (frame VOCE_SESS 14/14 a R10, [voice_direct.h](../firmware/v3/src/voice_direct.h)): la chiamata esce ogni 5 s per 25 s; chi è chiamato misura il livello e risponde (nominativo, posizione, RSSI/SNR); il chiamante sceglie il modo e manda tre conferme; poi **tutte e due passano al gradino del modo**. Schermo: «CERCO...» con il tempo che scorre, il nominativo che appare a caratteri grandi con locatore e distanza, poi in conversazione «TX/RX nominativo», modo, perdita e barre.
4. **Conversazione:** PTT = si parla (si può solo se l'altra non sta parlando); primo pacchetto di ogni over con nominativo, posizione e rapporto di ricezione. **Uscita solo a comando** (nessun timer verso la V2): menu «Passa alla VOCE» (riavvio) o `VEXIT` (avvisa l'altra con ESCI e poi `MODO VOCE`). Se l'altra esce, lo schermo dice «ha chiuso» e si resta dove si è.

**Semplificazione della prima versione (da confermare con l'autore):** **un solo modo per tutta la sessione, uguale nei due versi**, scelto alla negoziazione dal **più debole dei due collegamenti** (come per «due o più stazioni»). Non c'è ancora il modo per direzione e l'adattamento fra un over e l'altro del §7 di `voce-diretta-portata.md`: chi ascolta deve sapere su quale gradino ascoltare, e una proposta di modo persa farebbe perdere l'allineamento senza modo di accorgersene. Se il collegamento peggiora, oggi si esce e si richiama. Il rapporto di ricezione viaggia comunque in ogni primo pacchetto (si vede la perdita dell'altra).

**Altre scelte di questa versione**
- **Negoziazione senza PROBE:** il livello viene dall'HELLO (la chiamata) e dalla risposta; tempo previsto circa 6 s. Una risposta al chiamante con un livello sotto il modo più robusto (3 dB di margine) non viene data: il chiamante scade dopo 25 s.
- **700C a 42 byte per pacchetto:** i 12 frame da 28 bit del codec si impacchettano in 42 byte (`pack700c`), come nel riferimento.
- **Audio:** Codec2 creato nel modo scelto, microfono con pre-roll e AGC della v2 (`AudioIo`), 12 frame da 40 ms per pacchetto; nell'ultimo pacchetto di un over i frame mancanti si completano con silenzio. Un pacchetto perso vale 12 frame di «perso» (`playLost`).
- **Posizione:** sempre trasmessa (GPS, telefono o locatore `LOC`); senza nessuna posizione nota va un locatore vuoto e lo schermo non mostra distanza.
- **G.711, FSK e 2,4 GHz:** non ci sono (restano «presto»).
- **Bluetooth** resta acceso (telefono per posizione e registro); le immagini e il Sysop no.

**Provato sul PC:** frame VOCE e VOCE_SESS **byte per byte contro il riferimento Python** (`tests/vettori/vocediretta.txt`: 80 frame, 320 decodifiche anche di frame rovinati, 60 sessioni, 40 pacchetti 700C, scelta del modo su 120 livelli e 100 coppie), la **sessione fra due mobili simulate** (`tests/test_voice_direct.cpp`: collegamento a 3200 con livello alto, 700C quando un verso è debole, nessuna risposta dopo 25 s con cinque chiamate, 30 % di perdita, conferma persa, over con pacchetti persi contati, non si parla sopra, estranei e altri modi ignorati, uscita), il menu nei tre modi (`tests/test_menu_v3.cpp`), le schermate (`tests/test_display.cpp`) e la richiesta VOX nel reflector. **Non provato su schede vere, e probabilmente da correggere:**
1. tutto l'audio: microfono, Codec2 nei tre modi, riproduzione, tempi di codifica e decodifica, buchi fra i pacchetti;
2. la **commutazione TX/RX** (la radio trasmette in modo bloccante: 0,16-0,31 s per pacchetto) e il ritardo che crea;
3. i **riavvii** e la loro sincronia (chi chiama parte subito, chi risponde riparte dopo qualche secondo: le chiamate ogni 5 s per 25 s devono bastare);
4. la memoria in modo Voce V3 (audio + Codec2 + Bluetooth; non misurata);
5. la **qualità del parlato** del 700C e la comprensibilità con i buchi;
6. la **coesistenza** con le V2 vicine sulla stessa frequenza (le V2 non decodificano i frame V3 e il loro CAD non li vede: rischio di collisione, piano P8).

**Prova suggerita (due schede):** (1) tutte e due in modo Voce V2 con il firmware nuovo; (2) una preme Voce diretta → «Alte prestazioni», l'altra PTT al «VOCE V3?»; (3) guardare sulla seriale le righe `[voce V3]` (sessione, modo scelto, livello, gradino) e `[modo]`; (4) parlare a turni e dire com'è il parlato nei tre modi (a vicinanza il livello alto sceglie 3200: per provare 1200 e 700C abbassare la potenza con `POWER` o allontanare le schede); (5) mandare registro e righe seriali.

## 6m. Impostazioni dall'app, potenza a sottomenu, suono dei tasti in modo Dati (05/12/2026)

**Stato: scritto, provato sul PC e compilato dalla CI; MAI PROVATO SU UNA SCHEDA.**

**1. Impostazioni dall'app (modo Base ed Esperto).** Appena installato il firmware la scheda non ha nominativo e prima non si poteva impostarlo dall'app. Ora la scheda accetta dal Bluetooth gli **stessi comandi della seriale** (`C_CMD`/`E_CMD`, [ble-telefono.md](ble-telefono.md)) e la pagina del telefono (anche nell'app Android) ha il riquadro **«Impostazioni della scheda»**, che compare al collegamento:
- **Modo Base** (di partenza): avviso se manca il nominativo, **Nominativo** (maiuscolo, 3-8 caratteri), **Modo della scheda** (Dati, Voce, Voce V3, con conferma perché riavvia), **Potenza** (elenco delle scelte), **Frequenza dei dati**, **GPS** (T-Beam). Tutte le descrizioni lunghe, il Sysop, il registro e le note tecniche **non si vedono**.
- **Modo Esperto** (interruttore in alto, si ricorda): in più frequenza voce V2, diretta standard, shift, volume, soglia del microfono, locatore fisso, pausa fra i frame, gradino bloccato, FSKTUNE e FSKAGC, BEACON e TCXO, un **comando libero** con il suo riquadro di risposta, i pulsanti STATO, CFG, ORA, BOOST STATUS ed «Elenco dei comandi», il Sysop, il registro e tutte le descrizioni.
- La scheda risponde alla riga `CFG` con tutte le impostazioni in una riga: la pagina la legge al collegamento e dopo ogni comando.
- **Tecnica:** `Serial` nel firmware è ora un oggetto (`cmd_out.h`) che scrive sulla seriale e, durante un comando dal Bluetooth, anche in un buffer; così ogni risposta (POWER, BOOST, FREQ...) arriva all'app. Prima il nominativo e tutti i parametri si potevano cambiare solo da seriale.

**2. Potenza a sottomenu.** «Potenza» non cambia più valore a ogni conferma (difficile da capire): apre un **sottomenu con le scelte** (17 dBm massima, 14, 10, 7, 5, 2 minima SX1278 e, sull'SX1262, 0, −3, −6, −9), quella in uso col segno *; PTT scorre, volume conferma, «Indietro» o volume lungo tornano. Provato sul PC (`tests/test_menu_v3.cpp`).

**3. Suono dei tasti in modo Dati.** In modo Dati non c'era nessun feedback ai tasti. Ora c'è: i segnali del menu (apre, avanti, conferma, annulla, come nella v2) e **un tic breve a ogni pressione** (PTT 700 Hz, volume 900 Hz) fuori dal menu. **Risorse:** non riuso l'audio della v2 (circa 75 KB): un'uscita I2S **solo in trasmissione** con due buffer da 128 campioni e uno stack da 3 KB (`key_beep.h`, alcuni KB), con lo stesso amplificatore MAX98357A; il tono è suonato da un task a parte, non blocca il ciclo. Con 143 KB liberi dopo il Bluetooth in modo Dati la memoria basta; il firmware scrive all'avvio `[avvio] suono dei tasti ... (heap usato ... byte)` così si vede il costo vero. Volume: lo stesso `VOL` della voce (0-10), al massimo circa l'11 % del fondo scala. Nei modi Voce V2 e Voce V3 i segnali del menu suonano con l'audio che c'è già. Se l'uscita non parte il firmware continua senza suoni.

**Non provato su schede:** il comando dal Bluetooth su una scheda vera (e che le risposte più lunghe non intasino la coda del Bluetooth), la riconnessione dopo `CALL` o `MODO`, l'uscita audio dei tasti e il suo volume, e che il pin dell'amplificatore (sulla T3 è il GPIO25, condiviso col LED di bordo) si comporti come nella voce.

**07/12/2026: aborto all'avvio della voce sulla T3 («ALLOCAZIONE FALLITA: 1224 byte», poi riavvii a ripetizione).** Con il firmware `mobile_voce_t3` attuale la voce parte, arriva a 19,9 kB di heap dopo Codec2 e abortisce per mancanza di memoria (la T3 con la voce resta a pochi kB dal limite: a voce pronta ne restavano 22,7). Fra le aggiunte recenti, i comandi dal Bluetooth (C_CMD, 05/12) tenevano **2,8 kB di RAM fissa** (il buffer di `CmdOut` da 1,4 kB e quello della risposta da 1,4 kB). **Correzione:** i due buffer si prendono dallo heap solo per la durata di un comando dall'app e si liberano subito. Non provato su scheda: l'esito si legge dalla riga `[voce] heap libero dopo Codec2` e dall'assenza dell'aborto. Se non basta, altre riduzioni possibili: slot e code più piccoli, meno Bluetooth.
**Controllo prima delle ultime allocazioni (07/12/2026).** Dopo Codec2 l'avvio della voce controlla la RAM a 8 bit davvero libera (`ESP.getFreeHeap()` conta anche memoria usabile solo a 32 bit) e il blocco massimo; se non bastano per la radio della voce, il notificatore e il tap, la voce **non parte** e la scheda resta con i dati V3 (riga `[voce] MEMORIA INSUFFICIENTE …`), invece di abortire e riavviarsi a ogni accensione. La riga `[voce] RAM a 8 bit libera dopo Codec2: … servono almeno …` dice i numeri veri: mandarla se la voce non parte.
**Secondo caso, T-Beam V1.2 SX1278 di IU5SEK (07/12/2026): `assert failed: nlp_create nlp.c:194 (nlp->fft_cfg != NULL)` dentro Codec2** (allocazione da 4360 byte fallita, poi riavvii). Stesso difetto, un punto prima: il T-Beam ha 3,5 kB in meno della T3 (PMU e GPS), heap 182 616 all'ingresso della voce, 57 472 dopo la liberazione del blocco di Codec2, che ne chiede 41 kB. **Correzione:** un controllo anche **prima di Codec2** (`[voce] RAM a 8 bit libera prima di Codec2: … servono almeno …`): se la RAM a 8 bit non basta per Codec2 e per quello che segue, la voce non parte e la scheda resta con i dati V3. **Resta il problema di fondo:** la voce V2 con Bluetooth, PMU e GPS sulla T-Beam e sulla T3 sta a pochi kB dal limite, e ogni aggiunta lo rompe. Per un margine vero servono riduzioni (per esempio lo stack del loopTask da 20 kB, i buffer audio, il Bluetooth), da misurare con le righe `[voce] RAM a 8 bit libera …`.
