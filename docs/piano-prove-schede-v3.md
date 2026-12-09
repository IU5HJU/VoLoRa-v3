# Piano di prova su schede vere (V3): dal punto-punto al ping-pong

> **Aggiornamento del 08/12/2026:** la voce V2 è abbandonata nel firmware V3. Le prove **P8, P13, P20** e l'esito del 04/12/2026 parlano della voce V2 e restano come storico. Le prove della voce di oggi (standard, diretta, ripetitore del nodo) sono nella sezione «Prove della voce V3» in fondo.


**Stato (02/12/2026):** tutto il resto di questo piano è **provato solo sul PC**. Su schede vere sono state provate, a voce e senza registro, soltanto le cose elencate in [prove-laboratorio-v3.md](prove-laboratorio-v3.md) (testo e immagine fra due T3 via Bluetooth). Questo piano mette in fila le prove nuove, dalla più semplice alla più complessa, con ciò che il simulatore prevede e il criterio per dire «passata». Le regole di sicurezza del ricevitore (attenuazione 60-100 dB, mai senza carico) sono quelle di [prove-laboratorio-v3.md](prove-laboratorio-v3.md) e non si ripetono qui.

**Regola di compatibilità da non rompere in nessuna prova:** nodi, ripetitori e stazioni mobili devono **continuare a usare il protocollo V2 per la voce in tempo reale a 3200** ([compatibilita-v2.md](compatibilita-v2.md)). Una prova V3 non deve cambiare nulla alla V2: la prova P8 lo verifica.

## Materiale
| Serve | Per |
|---|---|
| 2 schede (T3, T-Beam o Heltec V3 a 433 MHz) | P0-P4 |
| 4-5 schede, meglio di tipi misti | P5-P7 (S, 2-4 ripetitori, D) |
| Un T-Beam con GPS (PPS) e uno con solo il telefono | P6 (orologio) |
| Un nodo V2 o una mobile V2 con voce a 3200 | P8 |
| Attenuatori da 20 dB (3 per coppia) e carichi da 50 Ω | tutte: i segnali veri si simulano con l'attenuazione |
| Computer con monitor seriale 115200 | leggere `LOG` e salvare `registro-scheda.txt` |

Ogni scheda: firmware dell'ambiente giusto (`mobile_t3`, `mobile_tbeam1262`, `mobile_heltec_v3`), `CALL` diverso, `FREQ` uguale, `LOG CLEAR` prima di cominciare. **Dopo ogni prova si salva il registro di ogni scheda** (nome: `P3-CQ-<data>-<scheda>.txt`) e si annotano attenuazione, potenza e distanza.

## Le prove
| # | Prova | Schede | Cosa si vede nel registro | Passata se | Il simulatore prevede |
|---|---|---|---|---|---|
| P0 | Avvio: display, Bluetooth, Wi-Fi, `LOG`, comandi `CALL`, `FREQ`, `POWER`, `TCXO` | 1 | motivo dell'ultimo riavvio, tensione batteria | tutti i comandi rispondono; l'Heltec mostra il display; la batteria è plausibile | - |
| P1 | Punto-punto, immagine di 5000 B a R10 e salita di gradino | 2 | cambi di gradino, perdita, riepilogo | oggetto intero con CRC giusto | 30-60 s a -100 dBm |
| P2 | Gradini lenti e perdita del collegamento con ritrovamento | 2 | ricerca a calendario, ritrovamento | ritrova il collegamento dopo aver tolto e rimesso un attenuatore | ricerca entro un giro del calendario |
| P3 | **CQ di gruppo** a 3 ricevitori | 4 | HELLO a giri, ACCEPT a slot, STATUS a slot | tutti e tre hanno l'oggetto; nessuno ha risposto fuori slot | circa 80 s per 3000 B (PC) |
| P3b | CQ di gruppo con uno molto più debole (-10 dB) | 4 | media ponderata, chi resta fuori, ritentativo indicato | il debole è fuori o a gradino più lento; il ritentativo lo nomina | come sul PC: resta dentro o fuori secondo il rumore |
| P4 | Orologio: stessa ora su 3 schede da telefono (NTP), da GPS e da PPS | 3 | sorgente e incertezza per scheda | scarto fra schede sotto la guardia del GRUPPO | ±5 ms con PPS, ±50-100 ms da telefono |
| P5 | **Ping-pong** con 3 ripetitori (S, R0-R2, D che non sente S) | 5 | GRUPPO, HAVE a slot, STATUS di D, revisione | D ha l'oggetto intero | 55-60 s per 5000 B a 6 dB |
| P5b | Ping-pong con un ripetitore spento a metà | 5 | due finestre senza HAVE, GRUPPO revisione + 1 | D finisce lo stesso | circa il doppio del tempo |
| P6 | Ping-pong con orologi diversi (uno da telefono, uno GPS, uno senza) | 5 | slot sfasati, frame persi per l'orologio | oggetto intero con la guardia del GRUPPO sopra lo scarto misurato | in sim oltre la guardia riesce circa la metà |
| P7 | Fontana a nodi ISO (quando c'è un nodo) | nodo + 2 | codice 2 del GRUPPO | invio a due destinatari con una trasmissione | - |
| P8 | Coesistenza con la V2: voce a 3200 sullo stesso canale e con la frequenza V3 vicina | nodo V2 + 2 | CAD, collisioni | la voce V2 è decodificata come prima della prova; nessun pacchetto V2 perso dal trasferimento V3 | **da misurare** |

## Prove aggiunte il 02/12/2026
| # | Prova | Schede | Passata se |
|---|---|---|---|
| P9 | **Testo predeterminato senza telefono, GPS né NTP**: `LOC`, `TEXT 1 ...`, `SENDTEXT 1` | 2 | l'altra scheda mostra il testo con nominativo, posizione e RSSI **una volta sola** (la seconda copia è scartata) |
| P10 | **Ora dai beacon**: `BEACON ON` su 3 schede in fila, la prima con telefono collegato | 3 | la seconda e la terza ricevono l'ora, incertezza ≈ 15 e 25 ms + deriva; l'errore misurato (con PPS o con un oscilloscopio sui GPIO) resta dentro l'incertezza |
| P11 | **Ora spenta**: nessuna sorgente | 3 | i turni a orologio restano sospesi, i testi partono, il display lo dice |
| P12 | **SYSOP V3**: STATO, POTENZA, SPEGNI A TEMPO e testo da remoto (serve il ruolo di nodo) | nodo + 1 | risposte firmate uguali a quelle del Python; contatore basso: esito 4 |
| P13 | **Voce V2 + testo V3 sullo stesso nodo** | nodo V2+V3 + 2 | la voce V2 a 3200 passa come prima mentre il nodo ritrasmette un TESTO V3 |

## Voce diretta fra due mobili (03/12/2026, ancora senza codice nel firmware)
| # | Prova | Schede | Passata se |
|---|---|---|---|
| P14 | **Negoziazione a R10** con la chiamata a un nominativo | 2 | collegate in circa **13 s con 3 PROBE** (decisione del 03/12/2026); lo schermo mostra il tempo, il nominativo e le barre |
| P15 | **Modi 3200 R5, 1200 R7, 700C R8** a distanze crescenti | 2 | la perdita di pacchetti per modo e la distanza alla quale supera il 20 % confermano (o smentiscono) i rapporti di portata x1,2 / 1,6 / 2,2 |
| P16 | **Comprensibilità** del 700C e del 1200 con buchi | 2 + ascoltatore | il parlato si capisce con il 10 % di pacchetti persi |
| P20 | **Firmware con la voce V2, avvio**: parte, display «ASCOLTO» con S, heap libero, `VSTATO` | 1 | `[voce] V2 pronta`; heap stampato |
| P21 | **Audio** (INMP441, MAX98357A) del firmware con voce | 1 | livelli come la v2 |
| P22 | **Voce V3 → V2** (PTT sulla V3, ascolto su scheda V2 Standard) | 1 V3 + 1 V2 | voce intelligibile |
| P23 | **Voce V2 → V3** | 1 V3 + 1 V2 | voce intelligibile, `RX nominativo` sul display |
| P24 | **Via ripetitore V2** (RELAYED, «via RPT», «ID») | 1 V3 + ripetitore V2 | come una scheda V2 |
| P25 | **Voce ↔ dati** (PTT durante un invio, invio durante una frase, ritorno alla voce dopo 20 s): tempi dei cambi, frame persi | 2 V3 | nessun blocco |
| P26 | **Richiesta in voce prima dei dati** (testo V2, PTT = SI, volume = NO): una scheda V2 vicina deve vedere il testo senza errori; SI → dati e immagine consegnata; NO e nessuna risposta → invio non partito, motivo 102/103 sul telefono; CQ con avviso | 2 V3 + 1 V2 | come descritto; tempi del dialogo misurati |
| P27 | **Negoziazione FSK** (R0-R2) fra due schede vicine, con il registro nuovo (livello stimato, gradini comuni, cambi di gradino): si deve vedere R0; altrimenti lo scivolamento R0 → R1 → R2 → R3 dice che il cambio FSK fallisce ([negoziazione-fsk.md](negoziazione-fsk.md)) | 2 | R0 negoziato a meno di -96 dBm di livello |
| P28 | **Sysop dall'app**: chiave nuova, comando STATO a un ripetitore V2 vero, risposta verificata nel telefono; contatore basso (risincronizzazione) | 1 V3 con voce + ripetitore V2 | risposta «eseguito» con stato e potenza |
| P29 | **Testo dall'app** (C_TEXT_SEND) e **registro della scheda via Bluetooth** (C_LOG) | 2 V3 + telefono | il testo arriva con posizione; il registro si scarica |
| P30 | **Modi Voce e Dati**: avvio in modo Dati (immagini come il firmware di riferimento); «Passa alla VOCE», riavvio, `[voce] heap libero a voce pronta`, PTT e ascolto con una scheda V2; «Passa ai DATI» e ritorno | 1 V3 (+ 1 V2) | in modo Voce la voce parte e resta memoria; in modo Dati le immagini funzionano |
| P19 | **Gruppo e ping-pong da seriale** (`PPGROUP`, `PPRELAY`, `PPD`): S + 2 ripetitori + D, oggetto di prova da 3000 byte a R9, ora dai beacon o dal telefono su S e sui ripetitori | 4 | `PPSTATO` su S passa a «avviato» entro circa 2 minuti e D riceve l'oggetto intero (registro: «ricevuto … CRC giusto»); prima senza GPS con ora dai beacon, poi con ripetitore spento a metà |
| P18 | **G.711 a R0/R1** (alta qualità): tenuta della commutazione TX/RX a 28 ms e occupazione reale 45-68 %; sensibilità FSK misurata | 2 | frame persi sotto il 2 % a -90 dBm |
| P17 | **Coesistenza** con una V2 sulla stessa frequenza durante la voce diretta | 3 | la V2 vicina non perde pacchetti; la voce diretta non viene coperta |

## Prove del ponte della voce col reflector (09/12/2026): v2 <-> V3, via rete o solo radio
Ponte nel reflector ([reflector-v3.md](reflector-v3.md) punti 12 e 12b), lato nodo e `VRETE`: **provati sul PC (traduzione, client del nodo vero, reflector Python e C++, un `vlnode` v2 vero che riceve), MAI su schede né su un server vero**. Prima di partire: reflector aggiornato (`reflector/aggiorna-reflector-v3.sh`) in modo voce 4, nodo con `REFLETTORE ...` e `RIPETITORE ON`, `RIPETITORE STATO` e il registro del reflector aperti.
| # | Prova | Schede | Si guarda | Esito atteso |
|---|---|---|---|---|
| P1 | **Il nodo si collega con la capacità VOCE**: log del reflector all'avvio del nodo | nodo + reflector | «dichiara il V3», nel nodo il collegamento su | collegamento attivo; nessun reset del nodo |
| P2 | **Mobile → nodo → rete → nodo lontano → mobile lontana**: A vicina al nodo N1, B vicina al nodo N2, i due nodi non si sentono in aria | 2 nodi + 2 mobili, reflector | `RIPETITORE STATO` su N1 (mandati su) e N2 (trasmessi da Internet), `VSTD` su B | B sente A con nominativo; ogni pacchetto una volta sola; nessun giro a vuoto |
| P3 | **Voce via rete spenta** (`VRETE OFF` o il pulsante dell'app) ripetendo P2 | come P2 | N1 ripete in aria ma non manda su; B non sente niente | nessun pacchetto in rete; riaccendendo (`VRETE ON`) torna come P2; `CFG` stampa `vrete=` |
| P4 | **Mobile V3 → nodo v2 (reflector)**: un nodo v2 vero collegato al reflector, un nodo V3 con una mobile | nodo V3 + mobile + nodo v2 | il nodo v2 trasmette in aria con RELAYED; una radio v2 (o la sua mobile) lo sente | START con nominativo, audio comprensibile, END; il nodo v2 non ripete la copia |
| P5 | **Nodo v2 → V3**: una stazione v2 parla (Standard, modo 4) attraverso il nodo v2 collegato al reflector | nodo v2 + nodo V3 + mobile V3 | la mobile V3 sente da nodo V3; **la distanza non compare** se il nodo v2 non manda la posizione (segnaposto `AA00aa`) | audio comprensibile, nominativo giusto, nessuna distanza inventata |
| P6 | **Un solo canale**: mentre parla la stazione v2, preme il PTT la mobile V3 | come P5 | `voice_blocked` nel reflector | la seconda voce si scarta; a fine turno si può parlare |
| P7 | **Due nodi V3 che sentono lo stesso turno** (aria in comune) | 2 nodi + mobile, reflector | quanti pacchetti arrivano al reflector, `voice_blocked`, chi trasmette da Internet | il reflector fa passare il primo nodo; nessun doppione in aria |
| P8 | **Aria occupata**: un turno da Internet mentre il nodo sente un turno in aria | nodo + 2 mobili | `downDropped` | il frame da Internet si scarta, l'aria vince |
| P9 | **Perdita e ritardo di Internet** (Wi-Fi debole, nodo lontano dal router): ascolto del parlato | come P2 | pacchetti persi (`VSTD`), qualità | misurare quanto regge; nessuna coda trasmessa in ritardo a turno finito |
| P10 | **Ponte spento nel reflector** (`--no-voice-bridge`) | come P4 e P5 | il nodo v2 non riceve la voce V3 e viceversa | niente passa; il testo v2 resta come prima |
| P11 | **Identificazione dopo un turno da Internet**: dopo 30 s | nodo + mobile | `RIPETITORE STATO` identificazioni | una identificazione `/N` |

## Cosa registrare, sempre
Scheda, ambiente di compilazione, `FREQ`, `POWER`, attenuazione totale, RSSI e SNR sentiti, tempo di inizio e fine, motivo di eventuali fallimenti (il riepilogo di fine invio lo dà), versione del firmware. Se una prova fallisce **non si ripete finché non si salva il registro**: il motivo vale più del successo.

## Punti non verificati che le prove devono chiarire
1. **Pin PPS (GPIO37 dell'Heltec)** e della T-Beam: l'impulso arriva e l'ISR lo conta? (P4)
2. **Batteria e TCXO dell'Heltec**: tensione letta dall'ADC e comando `TCXO ON/OFF` (P0).
3. **Plugin GpsTime dell'app Android**: l'ora del GPS del telefono arriva alla scheda con la sua età (P4).
4. **Display, menu e GPS** delle schede nuove (P0).
5. **Turni a orologio sulle radio vere**: il tempo di commutazione TX-RX reale contro la guardia di 150 ms (P5, P6).
6. **Slot a orologio con la CAD**: la V3 non fa CAD fra gli slot; da verificare che i frame V2 non ne escano coperti (P8).

## Dove guardare per le correzioni
I registri vanno confrontati con i vettori e i test del PC (`make -C firmware/v3 test`): una differenza di comportamento si riproduce prima nel simulatore (Python o C++) con gli stessi parametri e poi si corregge. Cosa è già in C++ e cosa no: [allineamento-mesh.md](allineamento-mesh.md), sezioni 12 e seguenti.


## Esiti della prova del 04/12/2026 (T3 con la voce V2, autore)

P19-P30 (voce V2 nel V3): **superati su T3:** avvio della voce, PTT (il nodo V2 sente), ricezione dei beacon, bip, menù, Bluetooth cifrato, cambio Voce/Dati con riavvio, registro con gli eventi della voce. **Da fare:** conversazione in ricezione, ripetitore, Diretta standard, Alte prestazioni, T-Beam, fasi dell'invio (OLED, app, registro) con due schede in modo Dati, FSK nella negoziazione.

CQ con il nodo e più mobili in copertura (principio «il nodo è alleato, non archivio»): casi Q1-Q16 in [prove-cq-nodo-v3.md](prove-cq-nodo-v3.md).

## Prove della voce V3 (08/12/2026): standard, diretta e ripetitore del nodo
Tutto **compilato dalla CI e provato sul PC, MAI su una scheda**. Da fare, nell'ordine, con le righe seriali da mandare (`VSTD`, `RIPETITORE STATO`, `LOG`):
| # | Prova | Schede | Si guarda | Esito atteso |
|---|---|---|---|---|
| V1 | **Avvio in Voce standard** (`MODO VSTD`, riavvio): parte l'audio, `[voce] heap libero …` | 1 mobile | heap libero dopo l'audio e dopo il Codec2, stack del loopTask | la voce parte, RAM con margine (non più la voce V2: ~168 kB in meno) |
| V2 | **Diretta standard tra due mobili** vicine: PTT a turni | 2 mobili | `VSTD`: trasmessi, sentiti, persi; qualità del parlato; tempi di codifica e decodifica | parlato comprensibile, nessun pacchetto perso a distanza breve |
| V3 | **Passaggio a caldo** Voce standard ↔ Voce diretta dal menu, senza riavvio | 1-2 mobili | nessun riavvio, `[voce] passo a caldo`, heap libero prima e dopo, ripetuto 20 volte | nessun crash, heap stabile (frammentazione del Codec2 da misurare) |
| V4 | **Voce diretta**: `VCALL`, negoziazione, modi 3200/1200/700C | 2 mobili | `[voce diretta]` stato e modo, parlato nei tre modi | come il piano del 05/12/2026 (modi lenti con la portata) |
| V5 | **Nodo ripetitore**: `CALL`, `LOC`, `RIPETITORE ON`, riavvio; mobile A vicina al nodo, mobile B lontana da A | nodo + 2 mobili | `RIPETITORE STATO` (ripetuti, sentiti, doppi, persi); su B `VSTD` con i pacchetti ripetuti | B sente A solo dal nodo; ogni pacchetto una volta sola |
| V6 | **Copia ripetuta in ritardo**: A rilascia il PTT subito dopo un pacchetto | nodo + 2 mobili | ultimo pacchetto e flag di fine arrivano a B | nessuna coda persa (limite 0,36 s da verificare in aria) |
| V7 | **Due nodi che si ascoltano**: stessa frequenza, poi frequenze diverse; `NODOVISTO` | 2 nodi + mobile | `RIPETITORE STATO` conflitti; chi ripete | in conflitto il nodo tace e lo segnala; su frequenze diverse nessuna collisione |
| V8 | **Testi del nodo come TESTO 14/12** (il nodo parla V3; la mobile ancora no) | nodo + mobile | `[nodo] TESTO V3 trasmesso` | da completare lato mobile |
| V9 | **Misura del fondo del microfono**: `MICMIS` in silenzio, poi «Misura il fondo» dalla pagina | 1 mobile in Voce | `CFG MIC fondo=… min=… max=…`; `VMIC` impostato | fondo tra −80 e −36, escursione sotto 12 dB |
| V10 | **Prova del microfono**: silenzio e voce | 1 mobile in Voce | differenza fra voce e silenzio | almeno 15 dB |
| V11 | **Toni** `TONI RF`: fase 1 e fase 2 con la radio in trasmissione | 1 mobile in Voce, antenna e nominativo | `CFG AUDIO f=…`, `m1/m2`, `rf pkts`; nessun reset | toni sentiti, nessun rientro di RF (< 5 dB) |
| V12 | **Prova del Codec2** `PROVACODEC` | 1 mobile in Voce | righe `[codec] memoria…` prima e dopo, `CFG CODEC raw=… dec=… encms=… decms=…` | allocazione riuscita, tempi per frame sotto 30 ms, nessun cambio dell'heap libero alla fine |

