# Studio: un canale comune a R10 per tutti i nodi, frequenze di lavoro diverse, voting e roaming (18/12/2026)

**STATO: STUDIO IN DECANTAZIONE (18/12/2026): l'autore (IU5HJU) lo ha chiesto e lo mette da parte per ora. Non si scrive codice e non si propongono modifiche su questa idea finché non la riprende.** Nessun codice, niente provato su schede. I tempi sono un **modello**: la durata in aria dei frame è calcolata con la formula del progetto (coincide con i valori già misurati o usati: HELLO 1,32 s, BEACON di posizione 1,155 s); i tempi di **cambio frequenza della radio non sono misurati**.

## 1. L'idea e la situazione di oggi
- **Oggi** tutta la rete usa **433,475 MHz** (nodi e mobili: «impostala uguale su tutte le schede»). Il nodo a riposo sta a R10, la sveglia è un HELLO R10 «voce» (`kOptVoice`, senza ACK), il nodo passa a R5 sulla **stessa frequenza**, ripete, e dopo 40 s torna a R10 (`docs/hello-r10-nodo-v3.md`). Il frame NODO già porta la frequenza del nodo.
- **L'idea:** **433,475 MHz a R10 diventa un canale comune di incontro** (come il canale di controllo di un sistema trunking). Ogni nodo a riposo ascolta lì. Dopo il risveglio il nodo **passa alla sua frequenza di lavoro** (diversa da nodo a nodo) e la comunica.
- **Cosa cambia di sostanza:** oggi più nodi vicini sono per forza in **isofrequenza** e il problema è **chi ritrasmette** (voting, `docs/voting-isofrequenza.md`). Con frequenze di lavoro diverse le zone di sovrapposizione non sono più zone di collisione ma zone di **scelta** (roaming).

## 2. Che cosa serve in più (tre pezzi)
1. **Un elenco dei nodi nella mobile:** nominativo, frequenza di lavoro, ultima qualità sentita. Si costruisce ascoltando il canale comune (il frame NODO e il BEACON dell'ora già lo trasportano o possono trasportarlo).
2. **Una sveglia indirizzata:** l'HELLO di sveglia con il nominativo del nodo scelto (`kOptDest` esiste già per gli oggetti; con destinatario l'HELLO dura **1,65 s** invece di 1,32 s, +0,33 s). Gli altri nodi che la sentono la ignorano.
3. **La mobile cambia frequenza due volte** per ogni primo PTT (verso la frequenza del nodo e, a riposo, di nuovo verso il canale comune).
Senza elenco (zona nuova) serve un'**offerta**: il nodo risponde sul canale comune con la sua frequenza (§5).

## 3. Pro
| | Perché |
|---|---|
| **Riuso delle frequenze** | Nodi vicini su frequenze diverse non si disturbano; spariscono i doppi accessi in aria e la necessità del canale di voto a 144,9 MHz **fra nodi con frequenze diverse**. Il voting resta solo fra nodi con la stessa frequenza di lavoro (e la pianificazione deve evitare di sovrapporli). |
| **Un solo posto dove cercare** | La mobile non deve conoscere né scandire le frequenze: sveglia sul canale comune e basta. |
| **Portata della sveglia** | A R10 si sente **15,5 dB meglio** che a R5: se la mobile raggiunge un nodo a R5, a R10 lo raggiunge di sicuro (come oggi). |
| **Spettro** | Un canale stretto e lento (R10, 125 kHz) per il controllo; il traffico largo (R5, 250 kHz, dati) si distribuisce su più frequenze. |
| **Cambiare frequenza a un nodo** costa poco | Se una frequenza è disturbata, il nodo ne usa un'altra e lo annuncia: nessuna mobile da riconfigurare. |
| **Dati di copertura migliori** | I BEACON di posizione a R10 (`docs/copertura-nodi-v3.md`) restano sul canale comune: **tutti i nodi in portata** sentono la stessa mobile, quindi si confrontano i nodi con gli stessi punti. |

## 4. Contro e rischi
1. **Una radio sola per nodo (T3, T-Beam: un SX1278/SX1262).** Mentre il nodo lavora sulla sua frequenza **non ascolta il canale comune**: una seconda mobile che chiama in quel momento **non riceve risposta** e non sa se il nodo è occupato o fuori portata. Oggi il nodo a R5 è già «sordo a R10» durante la tenuta (40 s) ma la mobile lo sa perché sente i frame RELAYED; con frequenze diverse **non li sente** se è ancora sul canale comune. Mitigazioni: il nodo annuncia «occupato» sul canale comune **prima di partire** (un frame, circa 1 s), oppure una seconda radio (più costosa).
2. **Il canale comune è un unico collo di bottiglia.** Sveglie, BEACON dell'ora, BEACON di posizione (1,155 s l'uno), offerte: tutto su un canale lento. Con collisioni tipo ALOHA il carico utile si ferma attorno al 18%: **10 mobili in movimento con un BEACON al minuto sono già circa il 19%** della sola posizione. Oggi è lo stesso problema, ma con più canali di lavoro il canale comune **resta uno**. **Va misurato** (occupazione reale, probabilità di collisione delle sveglie).
3. **Più ritardo al primo PTT.** Oggi circa 1,6 s (sveglia 1,32 s + due commutazioni). Con la frequenza già nota: sveglia indirizzata (+0,33 s) + due cambi di frequenza (**non misurati**). Con una **offerta** del nodo sul canale comune: +circa 1,0-1,2 s per l'offerta (frame da 8-14 byte a R10) + l'attesa per il voto (§5.2): **3,5-4 s al primo PTT**, troppo.
4. **Il nodo che non è stato scelto resta sveglio.** Due nodi in portata si svegliano, passano alla loro frequenza e aspettano lo START: uno solo lo riceve. L'altro resta fuori dal canale comune fino al **timeout** (oggi 40 s di tenuta; per un risveglio senza START servirebbe un timeout breve, per esempio 3-5 s) e intanto **non serve nessun altro**. Con la sveglia **indirizzata** il problema non c'è.
5. **La mobile che si sposta deve «uscire a guardare».** In voce la mobile sta sulla frequenza del suo nodo e non sente il canale comune: per sapere se c'è un nodo migliore deve tornarci (sorda alle chiamate) a finestre fisse. Costo: tempo sordo e BEACON più frequenti sul canale comune.
6. **Coordinamento delle frequenze.** Ogni frequenza di lavoro in più nella banda 430-440 va scelta e tenuta senza sovrapposizioni fra nodi vicini: lavoro di pianificazione per chi installa i nodi (oggi non serve: tutti uguali).
7. **Canale comune e canale di lavoro uguali** (nodo che lavora su 433,475) sono il caso di oggi: convivono, ma quel nodo è nella stessa condizione del canale comune (nessun vantaggio di riuso).
8. **Un solo punto di fallimento:** se il canale comune è occupato o disturbato non si sveglia nessun nodo, anche se i canali di lavoro sono liberi.
9. **Dati (immagini):** la ripresa di un invio interrotto è **annullata** (decisione 12): il roaming in mezzo a un oggetto **non è previsto**; si cambia nodo solo fra un oggetto e l'altro.

## 5. Voting (scegliere il nodo al risveglio)
**5.1 Voto della mobile con l'elenco (percorso normale, nessun frame nuovo).**
La mobile ha l'elenco dai frame NODO/BEACON (nodo, frequenza, qualità, età). Sceglie il nodo con il **margine migliore con isteresi di 3 dB** (valore di partenza già deciso per la mobile in `docs/voting-isofrequenza.md` §3.3), manda la **sveglia indirizzata** (1,65 s), passa alla frequenza del nodo e manda lo START: la **copia RELAYED** è la conferma (talk permit già esistente). **Nessuna offerta, nessun ritardo di voto.** Se dopo 2 sveglie non c'è copia: si prova il nodo successivo dell'elenco; se anche quello tace: «IL NODO NON MI ASCOLTA» come oggi.
**5.2 Offerta sul canale comune (zona nuova, elenco vuoto o vecchio).**
La sveglia è **non indirizzata**; ogni nodo che la sente (a riposo) calcola un **ritardo che diminuisce con il margine** (come l'elezione per qualità già studiata) e **ascolta**: se sente partire l'offerta di un altro nodo (preambolo rilevato) annulla la sua. Chi parte manda l'**OFFERTA** (circa 12 byte: nominativo, frequenza di lavoro in kHz, margine in dB, bit «occupato»; **1,155 s** a R10). Il passo fra i ritardi deve superare il tempo per rilevare il preambolo di un altro nodo a R10 (modello: 0,3-0,4 s a SF12, **non misurato**): con 20 dB di scala e passo 0,3 s sono 2-3 livelli, circa 0,6-0,9 s. **Costo totale: sveglia 1,32 s + attesa 0,6-0,9 s + offerta 1,16 s + cambio frequenza = circa 3,5 s.** Per questo è un percorso di **scoperta**, non il normale: dopo l'offerta la mobile ha l'elenco e passa al 5.1. Se due offerte collidono la mobile non sente niente e ripete la sveglia, come per l'HELLO perso di oggi.
**5.3 Voto fra nodi con la stessa frequenza di lavoro.** Resta l'elezione di `docs/voting-isofrequenza.md` (margine, ritardo, isteresi, canale di voto a 144,9 MHz oppure il nodo «muto» che aspetta 300 ms). Il piano delle frequenze deve ridurre i casi.

## 6. Roaming (cambiare nodo spostandosi)
Regole proposte, tutte coerenti con le decisioni già prese (nessun cambio a metà turno, isteresi 3 dB):
1. **Misura:** la mobile in voce vede la qualità dei frame RELAYED del suo nodo (RSSI/SNR a ogni pacchetto). Sotto una soglia (per esempio 6 dB sopra la sensibilità di R5) per 2 turni consecutivi: **cerca un altro nodo**.
2. **Ricerca:** a **fine turno**, con la voce ferma, la mobile **va sul canale comune** per una finestra (per esempio 3-5 s) allineata all'**orologio**: in quella finestra i nodi mandano il loro BEACON in **slot fissi dall'orologio** (come i turni già usati per i CQ di gruppo), uno ogni circa 1,2 s a R10. Aggiorna l'elenco.
3. **Decisione:** passa al nodo B solo se il suo margine supera quello del nodo A di **almeno 3 dB** per due osservazioni (isteresi), e **mai a metà turno**.
4. **Passaggio senza buchi (make-before-break):** sveglia **indirizzata a B** sul canale comune mentre A è ancora nella tenuta; la mobile passa alla frequenza di B; A scade da solo (tenuta di 40 s). La rete (reflector) riconosce le copie di una stessa sessione.
5. **A riposo** (mobile ferma, in Dati o in ascolto): resta sul canale comune e il suo elenco si aggiorna da solo con i BEACON: il roaming è gratuito, il costo c'è solo in voce.
**Costo:** per ogni finestra di ricerca la mobile è sorda alle chiamate sulla frequenza di lavoro; i nodi devono mandare BEACON più spesso sul canale comune (oggi ogni 10 minuti: con 6 nodi in una zona e una finestra ogni 60 s sarebbero circa 7 s di aria al minuto, **11% del canale**, da sommare ai BEACON di posizione).

## 7. Confronto con le alternative
| | Isofrequenza (oggi) | Canale comune + frequenze diverse (questo studio) | Due radio per nodo |
|---|---|---|---|
| Frequenze da coordinare | una | una comune + una per nodo | una comune + una per nodo |
| Doppi accessi in aria | **sì**, serve il voting | solo fra nodi con la stessa frequenza | come a sinistra |
| Primo PTT | 1,6 s | 2-2,5 s (elenco noto), 3,5 s (scoperta) | 1,6-2 s |
| Nodo occupato e nuova chiamata | sente sempre R10 | **non sente** (una radio) | sente |
| Collo di bottiglia | tutto un canale | il canale comune (controllo) | il canale comune |
| Hardware | quello di oggi | quello di oggi | **seconda radio per nodo** |
| Complessità del firmware | già fatto | elenco, sveglia indirizzata, offerta, roaming | più alta |

## 8. Come lo farei (a gradini, con una misura prima di ogni passo)
0. **Misure prima di scrivere codice:** (a) tempo di cambio frequenza e di ritorno in ascolto sulle schede (SX1278, SX1262); (b) occupazione del canale a R10 con le mobili che mandano i BEACON di posizione; (c) tempo per rilevare il preambolo di un altro nodo a R10 (CAD).
1. **Nessun cambio di comportamento:** i nodi pubblicano la **frequenza di lavoro** nel BEACON/NODO a R10 (campo che c'è in parte) e le mobili costruiscono l'elenco. Si vede dai log quali nodi si sentono dove.
2. **Sveglia indirizzata** con frequenza di lavoro ancora uguale per tutti (nessun cambio di frequenza): si prova il ramo nuovo senza il rischio.
3. **Una frequenza di lavoro diversa su due nodi di prova** e una mobile: prima la sveglia, poi lo START e la copia RELAYED.
4. **Roaming:** finestra di ricerca e isteresi, prima nel simulatore (`tools/sim_*`, aggiungere il modello a frequenze diverse), poi su schede.
5. L'**offerta** (§5.2) solo se serve per le zone nuove; oltre i 3 secondi di ritardo conviene farla a parte.

## 9. Decisioni aperte (all'autore)
1. Il canale comune resta **433,475 MHz a R10** o ne serve uno diverso da quello di lavoro di default?
2. Il nodo con una radio sola: va bene che **non senta** il canale comune mentre lavora, con un frame «occupato» prima di partire?
3. Si accetta che la **scoperta** (zona nuova) costi circa 3,5 s la prima volta?
4. Soglia e isteresi del roaming (proposta: 6 dB sopra la sensibilità per 2 turni, 3 dB di isteresi).
5. Chi decide le **frequenze di lavoro** per zona (lista concordata fra chi installa i nodi?).
