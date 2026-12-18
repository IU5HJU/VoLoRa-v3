# Studio: nodo a riposo a R10 e chiamata di sveglia «HELLO a R10» (versione ordinata, 14/12/2026)

> **Vedi anche (18/12/2026, studio in decantazione):** `docs/canale-comune-r10-v3.md`: la sveglia a R10 su un canale comune per tutti i nodi, con il passaggio alla frequenza di lavoro del nodo dopo il risveglio.

**STATO: STUDIO.** Nessun codice scritto per questa idea, niente provato su schede. Le decisioni qui sotto sono **indicazioni dell'autore (IU5HJU)**, non ancora realizzate. I tempi sono un **modello** (commutazione 0,15 s = `kGuardS`, **non misurata**); le durate in aria sono calcolate con `frameAirtimeS` (`estimate.h`).
Il diario cronologico con tutti i passaggi (e le idee scartate) è nella storia di git: `git log -- docs/hello-r10-nodo-v3.md`, versione `495400c`.

## 1. L'idea in breve
- **Oggi** il nodo sta a R5 (ripetitore della voce) e passa a R10 solo per i dati. Chi arriva solo a R10 non lo raggiunge.
- **Idea:** il nodo **a riposo sta a R10** (che è anche il gradino di incontro dei dati). Chi inizia a parlare lo **sveglia con un HELLO a R10**; il nodo passa a R5 e fa il ripetitore; dopo un po' senza voce torna a R10.
- **Perché R10:** sente 15,5 dB meglio di R5 (−137 contro −121,5 dBm). Se la mobile raggiunge il nodo a R5, a R10 lo raggiunge di sicuro (sul bilancio di collegamento; non sulle collisioni).

## 2. Decisioni dell'autore
| # | Decisione | Note |
|---|---|---|
| 1 | La chiamata di sveglia è **l'HELLO esistente** | niente frame nuovo; ritardo circa 1,6 s (frame da 4 byte avrebbe dato circa 1,1 s: ottimizzazione futura) |
| 2 | L'HELLO R10 «voce» **non ha ACK** | il «segno voce» sta in un'opzione dell'HELLO (da definire) |
| 3 | L'apertura della voce a R5 è **lo START normale**, senza HELLO R5 a parte | nessun frame in più |
| 4 | **Tenuta del nodo in voce: 40 s** dopo l'ultimo pacchetto, **regolabile dalla pagina del nodo** | copre TOT 30 s + pausa 5 s + margine |
| 5 | Il segnale «nodo sveglio» è il **flag RELAYED** dei frame ripetuti | nessun bit nuovo, nessuna modifica ai frame voce |
| 6 | **BEACON del nodo a R5 ogni 10 minuti**: «a riposo su R10, chiamami con HELLO R10» | il nodo esce a R5 per circa 0,3 s |
| 7 | «**Via nodo» sveglia sempre** quando non ha sentito un frame RELAYED negli ultimi 40 s (**rivista il 14/12/2026**: era «chiama solo se il nodo è noto», troppo invasiva) | nessuno stato «nodo noto», nessuna cache, nessuna dipendenza dal BEACON; dove il nodo non c'è si sceglie «Locale» |
| 8 | **BEACON «sono a R10»** quando il nodo torna a riposo | le mobili in attesa anticipano l'HELLO (riusa `windowHurried`) |
| 9 | **Tono di «pronto»** al primo PTT, **niente registrazione** durante l'attesa | |
| 10 | **La voce vince sui dati sempre**, **senza altri interventi** (opzione D) | rischio accettato, vedi §7 |
| 11 | Quando la voce interrompe i dati il nodo manda un **frame «interrotto per voce, riprova fra N s»** | circa +1 s alla sveglia, solo se c'era una sessione |
| 12 | ~~Ripresa degli oggetti~~ **annullata il 14/12/2026** (per ora): un invio interrotto **si rifà da capo** e il nodo **cancella i file incompleti** | già così oggi (`NodeData::stop()` cancella il file se la sessione non è finita); nessun codice nuovo |
| 13 | Le **finestre dati periodiche** sono superflue | **tolte il 14/12/2026** dal firmware (commit `7496305`) |

## 3. Stati del nodo
| Stato | Radio | Quando |
|---|---|---|
| **RIPOSO** | R10, ascolta | base; qui girano anche i dati (R10 = gradino di incontro) |
| **VOCE** | R5, ripetitore | entra con un HELLO R10 «voce»; resta finché sente voce, poi **tenuta 40 s**; poi RIPOSO |
| **DATI** | gradino negoziato | sessione dati aperta da un HELLO R10 «dati» |

- **Chiamata a vuoto:** dopo la sveglia, se non sente uno START entro pochi secondi, torna a RIPOSO.
- **Dopo i dati** il nodo resta a RIPOSO: non «torna alla voce» (più semplice di oggi).
- **BEACON dell'ora a R5** ogni 10 minuti (già oggi): da RIPOSO richiede una breve uscita a R5 (circa 0,3 s di sordità a R10). Con la decisione 7 rivista **non serve più per far «conoscere» il nodo**: resta per l'ora e per annunciare la tenuta.
- **Due nodi nella stessa zona e frequenza:** un solo HELLO li sveglia tutti e due; poi decide l'elezione di sempre (`docs/voting-isofrequenza.md`).

## 4. Che cosa fa la mobile in voce
1. **PTT.** Se sa che il nodo è sveglio per più di circa 3 s (ultimo RELAYED sentito + tenuta): parla.
2. Altrimenti, con «Via nodo»: **HELLO R10 «voce»** (senza risposta), poi l'apertura normale a R5 (START). Suona il **tono di «pronto»**.
3. **Conferma implicita, senza tempo in più:** sentire la copia RELAYED dei primi pacchetti. Se non arriva, può ripetere la sveglia a metà turno (da provare in aria).
4. «**Locale**»: non chiama mai il nodo, ritardo 0.
5. **Mobili che non sentono il nodo (parlano con chi è lontano):** sentono solo il mittente, non sanno che il nodo è sveglio, mandano una sveglia inutile (1,3 s a R10, innocua, 1,6 s di ritardo sul loro primo PTT dopo più di 40 s). Limite accettato.

### Comando dell'app (proposta, da confermare)
Oggi per la voce c'è solo «Voce via rete / solo radio» (`VRETE`, bit 6 `kFlagRadioOnly`): in tutti e due i casi il nodo ripete. Manca il «locale». Proposta a tre posizioni:

| Posizione | HELLO R10 | Ritardo primo turno |
|---|---|---|
| **Locale** | mai | 0 s |
| **Via nodo, solo radio** | quando serve | circa 1,6 s |
| **Via nodo + rete** | quando serve | circa 1,6 s |
Aperti: che cosa fa un nodo già sveglio che sente una voce in «Locale» (ripete lo stesso, proposta; oppure serve un bit «non ripetere», che non c'è: vedi §5); posizione di partenza; se «Locale» registra comunque «nodo sveglio».

## 5. Segnale «nodo sveglio»: il flag RELAYED
- **Regola:** una stazione che sente un frame RELAYED sa che il nodo è sveglio adesso. «Sveglio fino a» = ultimo RELAYED sentito + tenuta (40 s, o il valore annunciato nel BEACON del nodo a R5).
- **Perché non un campo nuovo** (verifica sul codice, 14/12/2026): nel byte 2 del frame VOCE 14/13 **tutti gli 8 bit sono usati**.

| Bit | Valore | Significato |
|---|---|---|
| 0 | 0x01 | START |
| 1 | 0x02 | LAST |
| 2-4 | 0x1C | modo Codec2 (3 bit); nella voce standard sempre 0, e il decoder **scarta** gli altri valori |
| 5 | 0x20 | RELAYED |
| 6 | 0x40 | solo radio |
| 7 | 0x80 | parità (richiede i bit 0-4 a zero) |
Nel START i campi del rapporto (`lossPct`, `proposed`, `heard`) sono tutti usati e il rapporto è regola fissa. Usare i bit 2-4 farebbe scartare quei frame alle schede già caricate.
- **Possibili aggiunte dopo, se serve:** un frame del nodo a parte (circa 0,03 s di aria) per chi non lo sente, oppure i bit 2-4 con aggiornamento di tutte le schede.

## 6. Tempi (modello, non misurati)
Durata in aria a R10 (calcolata con `frameAirtimeS`, preambolo da solo circa 0,4 s):

| Frame | R10 | R5 |
|---|---|---|
| 2-4 byte | 0,83 s | 0,015 s |
| 6-10 byte | 0,99 s | 0,02 s |
| 12-14 byte | 1,16 s | 0,02 s |
| **HELLO (17 byte)** | **1,32 s** | 0,026 s |
| HELLO con destinatario (27 byte) | 1,65 s | 0,033 s |
| risposta HELLO (21 byte) | 1,48 s | 0,028 s |

**Primo pacchetto di voce dopo un riposo** (HELLO senza ACK, START come apertura): commutazione 0,15 + HELLO R10 1,32 + commutazione/guardia 0,15 = **circa 1,6 s**, più il CAD a R10 (**non noto**, non incluso).
- **Una volta per QSO:** con TOT 30 s e pause di 3-5 s la tenuta di 40 s copre il QSO intero; chi risponde sente RELAYED e non chiama. Turni successivi: 0 s.
- **HELLO perso:** attesa risposta circa 2,6 s (2 guardie + frame da 48 byte a R10) più un nuovo HELLO, circa +4 s a tentativo.
- Già presenti oggi (log del 09/12): scorta di ascolto circa 0,9 s e nominativo che compare circa 5 s dopo il PTT: i ritardi si sommano.
- **Sveglia a un altro gradino** (R9 0,2 s, R8 0,12 s per 4 byte): il nodo a riposo ascolta un solo gradino, oggi R10; cambiarlo toccherebbe tutto il calendario. **Non consigliata.**

## 7. Dati nello schema nuovo
- **Nodo a RIPOSO:** la mobile in Dati manda l'HELLO R10 (con la sua risposta, porta RSSI/SNR per la negoziazione) e va avanti. **Niente fase R5** del dialogo di oggi (il TESTO «V3 …>…/N IMG 38KB» + SÌ).
- **Nodo in VOCE:** la mobile **vicina** manda il TESTO a R5 e aspetta il SÌ, come oggi; la mobile **lontana** (sente solo R10) aspetta il BEACON «sono a R10» (decisione 8): attesa massima = tenuta rimasta, **al massimo 40 s**.
- **La mobile in Dati non sa in che stato è il nodo** (non sente R5): prova in sequenza HELLO R10 poi, se non risponde, il messaggio a R5. «Qualche secondo in più» per un'immagine è accettato.
- **SÌ/NO del nodo** (spazio SD, tipo ammesso) oggi sta nel dialogo a R5; con l'HELLO R10 deve stare nella risposta o in un rifiuto dell'OFFER. **Non verificato nel codice.**

### Voce contro dati (decisioni 10-12)
- **Limite fisico:** il nodo ha una radio sola. Sente l'HELLO R10 «voce» **solo se in quel momento ascolta R10**. In una sessione dati **a R10** la sente fra un frame e l'altro; in una sessione **a un altro gradino** (R0-R9) non sente né R10 né R5: la voce non può vincere finché la sessione non finisce.
- **Durata di una sessione per 20 kB** (`scala-modi.md`, senza conferme né ritrasmissioni): R5 16 s, R6 28 s, R7 49 s, R8 98 s, R9 3 min, R10 12 min; gli oggetti arrivano a 64 kB (`NodeData::kMaxObject`), circa 3,2 volte di più.
- **L'autore ha scelto D (nessun intervento):** la voce vince solo dove il nodo la sente. Un invio dati lento può bloccare la voce per minuti. Il rischio è accettato.
- **Frame «interrotto per voce, riprova fra N s»** (circa 0,8-1 s a R10): lo manda il nodo prima di lasciare R10, solo se ha sentito la chiamata.
- **Ripresa degli oggetti: annullata per ora** (14/12/2026). Il mittente **riprova da capo** con una nuova sessione; il nodo **cancella il file incompleto** (come già fa). Il mittente oggi aspetta fino a 900 s (`kGiveUpS`) prima di arrendersi: con il frame «interrotto» deve sapere che riprovare fra N s è inutile prima, oppure si accorcia l'attesa.

## 8. BEACON
- **BEACON del nodo a R5, ogni 10 minuti:** porta l'ora (come oggi) e annuncia «a riposo su R10» con la tenuta (proposta: `winIn = 255`, `winLen` = tenuta, §14). **La mobile non ne ha più bisogno per decidere se svegliare** (decisione 7 rivista): lo usa solo per l'ora e, se lo sente, per la tenuta; senza, usa 40 s.
- **BEACON «sono a R10»** (BEACON a 18 byte con `winIn = 0`, `mesh_group.h`) quando il nodo torna a RIPOSO: le mobili lontane in attesa del prossimo HELLO lo mandano subito. Questo lato è **già nel firmware della mobile** (`Station::onBeacon`, `windowHurried`, prova `helloHurry`); manca solo il lato nodo.

## 9. Punti ancora aperti
1. ~~Segno «voce» nell'HELLO~~: **deciso, vedi §14.5** (opzione TLV 12, lunghezza 0).
2. **Posizione della tenuta** nel BEACON e valore predefinito.
3. ~~Comando «Locale / Via nodo»~~: **deciso, vedi §14.5**.
4. **Sveglia e voce locale in corso:** l'HELLO R10 dura 1,3 s e il CAD a R10 non vede la voce a R5; se due mobili parlano in «Locale» e una terza sveglia il nodo, la sveglia può disturbarle (**reiezione fra SF12/125 kHz e SF7/250 kHz non misurata**). Mitigazione: CAD a R5 prima della sveglia.
5. **Compatibilità:** mobili con firmware vecchio non svegliano il nodo e non vengono ripetute (RELAYED non lo cambia); voce dal reflector solo a nodo già sveglio.
6. **Voce diretta fra mobili:** i cicli da 10 s a R10 restano; verificare la sovrapposizione con il BEACON R10 del nodo.
7. **Due chiamate insieme:** gli HELLO R10 si sovrappongono, nessuna conferma, nuovo tentativo a caso (come per il PTT).
8. **Frame «interrotto per voce»** (§7): formato, tempi, lato mittente (pausa e nuovo tentativo da capo). La **ripresa degli oggetti** è annullata per ora.
9. ~~Dati via nodo~~ (ordine dei tentativi e rifiuto): **deciso, vedi §14.5**.

## 10. Da misurare prima di costruire
- Il vero tempo di commutazione R5↔R10 del nodo e della mobile (log con i tempi dei passaggi di gradino).
- La durata del CAD a R10.
- Se il nodo, tornando dalla voce, ascolta R10 con la stessa affidabilità.
- La reiezione fra i due gradini (punto 4).
- Con quanto traffico di voce il nodo passa il tempo a R5.
Poi: simulatore del nodo a due stati con le mobili di `test_voice_repeater`, e solo dopo le schede.

## 11. Impatto sul lavoro (ampiezza, nessun codice)
- **Nodo:** stato RIPOSO a R10, passaggio R10→R5 su sveglia, tenuta, ritorno con BEACON, BEACON dell'ora a R5 con uscita breve, frame «interrotto», tenuta regolabile dalla pagina del nodo. (Ripresa degli oggetti: annullata per ora.)
- **Mobile:** sveglia prima del PTT se il nodo non è «sveglio» (nessun RELAYED da 40 s), tono di «pronto», comando «Locale / Via nodo», dialogo dati a due passi.
- **Protocollo:** segno «voce» nell'HELLO; nessuna modifica ai frame voce.

## 12. Che cosa c'è già nel codice
- HELLO R10 per i dati, HELLO con posizione opzionale (il nodo sa chi lo ha svegliato), flag RELAYED, il nodo che ripete la voce, `RadioOnly`.
- Anticipo dell'HELLO alla ricezione di un BEACON a finestra aperta (mobile): `Station::onBeacon`, `windowHurried`, `helloWaiting`; BEACON a 18 byte (`encBeaconWindow`).
- **Tolta il 14/12/2026:** la finestra dati periodica del nodo (10 s ogni 60 s, campo della pagina del nodo, `winev`); la versione c'è in git nel commit `c28b9ca`.

## 13. Riferimenti
`docs/ascolto-gradini-turni-v3.md` (gradini, arbitro voce/dati), `docs/voce-standard-v3.md` (frame voce, flag), `docs/scala-modi.md` (gradini e tempi), `docs/voting-isofrequenza.md` (due nodi), `firmware/v3/src/node_radio.h`, `voice_repeater.h`, `voice_direct.h`, `voice_std.h`, `medium.h`, `mesh_group.h`.

## 14. Analisi dei punti aperti del §9 (14/12/2026)
Letture di codice fatte il 14/12/2026; **le soluzioni sono proposte, non decisioni**.

1. **Segno «voce» nell'HELLO.** Le opzioni TLV usate sono 5-11 (`frames.h`); la prima libera è la 12 (proposta `kOptVoice`, lunghezza 0: +2 byte). **HELLO fino a 20 byte dura sempre 1,32 s a R10**; con l'opzione si arriva a 19 byte: **nessun costo in aria**. Oltre 20 byte salta a 1,48 s (per esempio con la posizione, 7 byte): la sveglia **non** porta posizione (il nodo sa già chi chiama dal nominativo).
2. **Tenuta nel BEACON.** Il BEACON a 18 byte (`encBeaconWindow`) ha già `winIn` (255 = «dati sempre aperti») e `winLen`. Proposta: il nodo **a riposo a R10 manda `winIn = 255` e `winLen` = tenuta in secondi**. Nessun byte nuovo, nessun formato nuovo. Fa anche da **marcatore «questo nodo riposa a R10»**: un nodo con firmware vecchio (riposo a R5) manda 16 byte e la mobile **non** manda la sveglia. Il BEACON «sono a R10» di ritorno usa lo stesso formato; l'anticipo dell'HELLO della mobile oggi richiede `winIn == 0` e va esteso a 255.
3. **«Locale» con il nodo sveglio.** I bit del byte dei flag sono tutti usati (§5): **non esiste un bit «non ripetere»**. Quindi l'opzione B è impossibile senza cambiare il formato. **«Locale» = «io non chiamo il nodo»**; se il nodo è già sveglio ripete lo stesso. «Locale» registra comunque «nodo sveglio» (RELAYED) senza costo. Posizione di partenza proposta: **«Via nodo + rete»** (come oggi `VRETE` acceso): dove il nodo non è noto non costa niente.
4. **Sveglia che disturba una voce locale.** La mobile che parla fa già il CAD a R5 prima del PTT: la sequenza diventa **CAD R5 → sveglia R10 → CAD R5 → START**. Il disturbo resta solo per stazioni fuori dalla portata di chi sveglia (terminali nascosti). Reiezione fra i due gradini **non misurata**.
5. **Compatibilità.** Mobili vecchie: non svegliano, non sono ripetute a nodo a riposo. **Nodo vecchio + mobile nuova:** il nodo vecchio non manda `winIn = 255`, quindi la mobile non sveglia (punto 2). **Nodo nuovo + mobile vecchia:** la mobile non sveglia il nodo, la voce non è ripetuta.
6. **Voce diretta.** I cicli da 10 s a R10 restano. Il BEACON dell'ora a R10 del nodo, ora che il nodo è già a R10, non ha più bisogno di uscire da R5: si manda nella solita finestra riservata (8,1-8,4 s). Una sveglia di 1,3 s può cadere in uno slot di una mobile in voce diretta: raro, da misurare.
7. **Due sveglie insieme.** Si sovrappongono a R10: il nodo ne decodifica una (effetto cattura) o nessuna. Nessuna sveglia sentita = nessun RELAYED. **Mitigazione:** attesa casuale (0-0,3 s) dopo il CAD R10 e **ritentare se i primi pacchetti non vengono ripetuti** (conferma implicita, §4). Il CAD R5 prima dello START serializza le due voci come oggi.
8. **Frame «interrotto per voce».** Esiste già il frame **ABORT** (`frames.h`, tipo 11: sessione + 1 byte di motivo): oggi lo manda solo il mittente e **nessuno lo gestisce in ricezione** (il ricevente chiude per silenzio). Proposta: motivo nuovo «interrotto per voce» + 1 byte «riprova fra N s» (circa 0,99 s a R10), e nel mittente un'azione «pausa N s, poi HELLO R10». **Ripresa degli oggetti:** il protocollo **non ha** la ripresa (oggi chi non accetta **tace**: `ignoreAppend`; un oggetto interrotto riparte da capo con una nuova sessione). Serve: il nodo tiene il file e la mappa dei pezzi ricevuti, e l'OFFER/ACCEPT porta «ho già N byte». Da disegnare, **è il lavoro più grande della lista**.
9. **Dati via nodo.** Le mobili in Dati ascoltano R10: sentono i BEACON R10 del nodo e quindi sanno che esiste. **Ordine dei tentativi:** HELLO R10 (nodo a riposo risponde subito); se tace (nodo in voce) → TESTO a R5 + SÌ come oggi. Costo del tentativo a vuoto circa 2,6 s: accettato («qualche secondo»). **SÌ/NO:** oggi un nodo che non accetta **tace**; non c'è un NO. Il rifiuto per spazio SD o tipo resta il silenzio (poi scade), oppure va aggiunto un ABORT con motivo (stesso frame del punto 8).

### 14.1 Punto nuovo emerso: l'avvio della mobile
Con la regola «Via nodo chiama solo se il nodo è noto» (decisione 7), una mobile appena accesa **non conosce il nodo per fino a 10 minuti** (il BEACON R5 esce ogni 10 minuti): in quel tempo non sveglia il nodo e la sua voce non è ripetuta. Opzioni: (a) accettarlo; (b) **una sola prova di sveglia al primo PTT**, e se non sente RELAYED nei primi pacchetti non riprova per 10 minuti (impara così anche «nodo vecchio o assente»); (c) BEACON R5 ogni 5 minuti. **Da decidere.**

### 14.2 Il problema dell'avvio, analisi più a fondo (14/12/2026)
**Da dove nasce.** Dalla **decisione 7** («Via nodo» chiama solo se il nodo è «noto»), che è stata **proposta come raccomandata nell'analisi dello studio** e accettata dall'autore, **combinata** con la decisione 6 (il BEACON R5 ogni 10 minuti è l'unico annuncio) e con la premessa dell'idea (un nodo a riposo a R10 è muto a R5). Nessuna delle tre sola crea il problema.

**Quando morde.**
- Una mobile appena accesa, o che **entra nella zona del nodo** (una mobile si muove!), non lo conosce finché non sente un BEACON R5 o un frame RELAYED. Attesa media circa 5 minuti, al massimo 10, **se il BEACON arriva sempre**.
- Chi ne soffre è **il primo che parla dopo un periodo di silenzio** (il nodo dorme, nessun RELAYED da imparare). Dove c'è traffico il problema non esiste: ogni RELAYED insegna.
- Il sintomo è silenzioso: la voce non viene ripetuta e **nessuno lo dice**; sembra un nodo guasto.
- **Ai margini peggiora** (modello con probabilità **ipotetiche, non misurate** di sentire un BEACON): con p = 0,8 per BEACON la mobile resta «ignota» il 2 % del tempo; p = 0,5, il 18 %; p = 0,3, il 41 % (finestra «noto» di 25 minuti = 2,5 BEACON, (1−p)^2,5); l'attesa media per il primo BEACON sentito è circa 10/p minuti (12, 20, 33 minuti). Per reciprocità del percorso chi è sentito dal nodo a R5 di solito sente il suo BEACON a R5, **ma solo se il nodo trasmette con potenza simile** (non verificato).

**Opzioni, con i costi.**
- **(a) Accettarlo.** Costo nullo; il primo utente in zona silenziosa resta senza nodo per minuti. Le comunicazioni dirette fra mobili vicine funzionano comunque a R5.
- **(b) Una prova di sveglia al primo PTT**, con «cache negativa»: se nei pacchetti seguenti non si sente RELAYED, non si riprova per un po'. Costo: 1,6 s una volta al primo PTT, più 1,3 s di aria a R10. In una zona **senza nodo**: 1,6 s ogni volta che passa la cache negativa. Proposta di raffinamento: cache negativa **crescente** (10, 20, 40 minuti, tetto 60); ogni BEACON o RELAYED sentito **azzera** la cache e imposta «noto».
- **(c) BEACON R5 ogni 5 minuti.** Dimezza l'attesa media (circa 2,5 minuti); costa al nodo 0,3 s di sordità a R10 ogni 5 minuti e 0,03 s di aria. **Non elimina** l'attesa, quindi non risolve la mobile che entra in zona.
- **Combinazione consigliata: (b), con la cache crescente.** (c) solo se le misure mostrano che serve.

**Attenzione: la prova (b) dipende da una cosa non provata.** Per capire se la prova è riuscita la mobile deve sentire **la copia RELAYED mentre sta ancora parlando** (nelle pause fra i pacchetti): `docs/voce-standard-v3.md` §4 dice che la copia finisce in 0,458 s, prima del pacchetto seguente (0,48 s), e lo dichiara «stretto, **da verificare in aria**». Se non si sente, la mobile impara solo a fine turno o dal BEACON. Nel dubbio la regola prudente è «dopo una prova senza esito chiaro si presume il nodo presente per 10 minuti».

**Effetto sulla decisione 7.** La (b) la **ammorbidisce**: «una sveglia per periodo» invece di «mai se non noto».

### 14.3 Decisione 7 rivista (14/12/2026)
- **Nuova regola, scelta dall'autore: «Via nodo» sveglia sempre** quando non ha sentito un frame RELAYED negli ultimi 40 s (tenuta). **Sostituisce** «chiama solo se il nodo è noto» e le opzioni (a), (b), (c) del §14.2, che restano come storia.
- **Il problema dell'avvio (§14.1-14.2) sparisce:** non c'è più stato «noto», cache negativa né dipendenza dal BEACON R5 per decidere. Una mobile appena accesa o appena entrata in zona sveglia al primo PTT.
- **Dove il nodo non c'è** si sceglie «Locale» (ritardo 0 s, niente sveglia). Il comando è la decisione dell'utente.
- **Costo accettato:** in «Via nodo» senza nodo (o con un **nodo vecchio che riposa a R5 e ripete già da solo**) la sveglia costa 1,6 s al primo PTT di ogni QSO e 1,3 s di aria a R10, senza effetto. Durante la transizione ai nodi nuovi conviene aggiornare prima i nodi, o usare «Locale».
- **Il BEACON R5** non serve più alla mobile per decidere; resta per l'ora (come oggi) e, se sentito, per la tenuta. Il marcatore `winIn = 255` («questo nodo riposa a R10») non è più necessario per evitare sveglie inutili; può restare come informazione.
- **Cose che restano vere:** la conferma implicita (RELAYED sentito nei primi pacchetti) per accorgersi che la sveglia è fallita (da provare in aria); la ripetizione della sveglia a metà turno.

### 14.4 Ripresa degli oggetti annullata (14/12/2026)
- **Decisione 12 annullata per ora:** niente ripresa. «Nella realtà basta riprovare un invio»; il nodo cancella i file incompleti.
- **Conseguenze:** nessun lavoro sul protocollo (niente «ho già N byte» nell'OFFER/ACCEPT, niente mappa dei pezzi sul nodo). **Era il lavoro più grande della lista** (§14 punto 8): la lista si accorcia.
- **Resta:** il frame ABORT con motivo «interrotto per voce» + «riprova fra N s» (decisione 11) e l'azione del mittente «pausa N s, poi nuova sessione da capo».
- **Costo accettato:** una sessione interrotta dopo molti pezzi si rifà intera (a gradini lenti può valere minuti di aria persi).
- **Riapribile:** la ripresa si può riprendere in futuro; la nota di progetto (OFFER/ACCEPT con offset, mappa dei pezzi) è nel §14 punto 8.

### 14.5 Risposte dell'autore del 14/12/2026 (comando, ordine dati, rifiuto, segno voce)
- **Comando della voce: tre posizioni** «Locale / Via nodo solo radio / Via nodo + rete», **di partenza «Via nodo + rete»** (come oggi). «Locale» non chiama mai il nodo; registra comunque «nodo sveglio» (RELAYED); se il nodo è già sveglio **ripete lo stesso** (non esiste un bit «non ripetere»).
- **Dati via nodo, ordine dei tentativi:** **prima HELLO R10**, poi, se il nodo tace (è in voce), il **TESTO a R5 con il SÌ** come oggi. Il tentativo a vuoto costa circa 2,6 s.
- **Rifiuto del nodo** (SD piena, tipo non ammesso, oggetto grande, nodo occupato): **frame ABORT con motivo** (il frame esiste già, `frames.h` tipo 11). Il **mittente deve gestire l'ABORT in ricezione**, oggi non lo fa. Lo stesso frame porta il motivo «interrotto per voce» + «riprova fra N s» (decisione 11).
- **Segno «voce» nell'HELLO R10: opzione TLV 12, lunghezza 0** (2 byte in più, HELLO da 19 byte, sempre 1,32 s a R10). L'HELLO dei dati resta com'è. **Verificato leggendo `frames.h`:** i decoder (`optsValid`, `findOpt`) controllano solo la struttura TLV e saltano le opzioni sconosciute, quindi **un nodo o una mobile vecchi ignorano l'opzione 12** (nessun rifiuto del frame).
- **Ancora aperti:** codici dei motivi dell'ABORT; formato di «riprova fra N s»; comportamento del mittente (pausa, nuovo tentativo, quando arrendersi); misure su schede; simulatore a due stati.

## 15. Specifica dei cinque punti rimasti (14/12/2026) — da qui si scrive codice
Decisa il 14/12/2026 su richiesta dell'autore («definiamo questi punti ed inizia a scrivere codice»). Valori scelti dall'assistente dove l'autore non aveva indicato, **da rivedere dopo le misure**.

### 15.1 Codici dei motivi dell'ABORT
Frame ABORT (`frames.h`, tipo 11): intestazione con la sessione, poi **motivo (1 byte)** e **riprova (1 byte, nuovo)**.

| Motivo | Nome | Chi lo manda | Riprova di base |
|---|---|---|---|
| 1 | ANNULLATO | il mittente (esiste già) | 0 |
| 2 | OCCUPATO | il nodo: altra sessione o voce in corso | 20 s |
| 3 | PIENO | il nodo: SD piena o quota del mittente | 0 |
| 4 | TIPO | il nodo: tipo di oggetto non ammesso | 0 |
| 5 | GRANDE | il nodo: oltre 64 kB (`kMaxObject`) | 0 |
| 6 | VOCE | il nodo: interrotto per voce | tenuta (40 s) |
| 7-15 | riservati | | |
- **Allineati ai motivi del dialogo a R5** (`node_responder.h`: PIENO, OCCUPATO, GRANDE, TIPO): stesse parole, un numero ciascuno.
- **Decoder vecchi:** il frame con 2 byte di corpo si decodifica come prima (`bn >= 1`); il secondo byte è ignorato. Un mittente vecchio non gestisce l'ABORT in ricezione e chiude per silenzio, come oggi.

### 15.2 Formato di «riprova fra N s»
- Secondo byte dell'ABORT: **0 = non riprovare**; **1-254 = secondi**; **255 = più di 254 s (circa 4 minuti)**.
- Il nodo lo imposta con la tenuta rimasta (VOCE) o 20 s (OCCUPATO). Non è una promessa: è l'attesa **minima** utile.

### 15.3 Comportamento del mittente
1. **Alla ricezione di un ABORT per la propria sessione** (da qualcuno che non è il mittente stesso) l'invio **si ferma subito**: nessun altro frame in aria. Il risultato è «interrotto dal nodo» con motivo e riprova.
2. **Riprova = 0** (PIENO, TIPO, GRANDE): **definitivo**; l'app dice il motivo, **nessun nuovo tentativo**.
3. **Riprova > 0** (OCCUPATO, VOCE): **l'app aspetta N s più un margine casuale 0-20 %** e rimanda **lo stesso invio da capo** con una sessione nuova (`C_BEGIN` rimandato, come per `ERR_ASK_GO`). Il firmware non riprova da solo.
4. **Si arrende** dopo **3 interruzioni consecutive** dello stesso oggetto («nodo occupato»), o quando il tempo totale dal primo tentativo supera i **15 minuti** (`kGiveUpS` = 900 s).
5. L'app mostra: «Interrotto dal nodo (voce), riprovo fra 40 s, tentativo 2 di 3».
6. **Se il nodo non manda l'ABORT** (non ha sentito la chiamata, o la sessione era a un altro gradino) il mittente si comporta come oggi: ritentativi dell'HELLO e fine per tempo.

### 15.4 Le misure su schede (piano)
Ogni misura serve a sostituire un numero del modello. Il firmware scrive una **riga di log** per ciascuna (da scrivere insieme al codice).
| # | Cosa si misura | Come | Sostituisce |
|---|---|---|---|
| M1 | Tempo di commutazione R5→R10 e R10→R5, nodo e mobile | riga `[radio] cambio R5→R10 in N ms` | 0,15 s del modello |
| M2 | Durata del CAD a R10 e a R5, e l'esito | riga `[radio] CAD Rx: N ms occupato=0/1` | CAD non incluso |
| M3 | Sveglia in aria: ora di invio sulla mobile, ora di ricezione sul nodo, istante di arrivo a R5 | righe `[voce] sveglia inviata` / `[nodo] SVEGLIA da X: R5 dopo N ms` | circa 1,6 s |
| M4 | La mobile sente la copia RELAYED del nodo durante il proprio turno? dopo quanti ms dal pacchetto | riga `[voce] RELAYED sentito N ms dopo il pacchetto K` | conferma implicita |
| M5 | Reiezione: due mobili in voce locale a R5, una terza sveglia il nodo; pacchetti persi | `VSTD sentiti/persi` prima e dopo | ipotesi sul disturbo |
| M6 | Tenuta reale e rientro a R10 | righe di entrata/uscita dei due stati con l'istante | 40 s |

### 15.5 Simulatore a due stati
Prova C++ sul PC (`tests/test_node_rest.cpp`, con `sim_world.h`), stessa struttura di `test_node_radio.cpp`: nodo (RIPOSO a R10 / VOCE a R5 / DATI) e mobili finte su un mezzo simulato. Scenari: (1) sveglia riuscita e voce ripetuta; (2) sveglia persa (collisione) e conferma implicita mancante; (3) tenuta: rientro a R10 dopo 40 s dall'ultimo pacchetto; (4) sveglia durante una sessione dati a R10: ABORT «VOCE», il mittente aspetta e rifà da capo; (5) rifiuto con ABORT (PIENO, GRANDE, TIPO); (6) chiamata a vuoto: nessuno START e ritorno a RIPOSO.

### 15.6 Ordine di lavoro
1. Protocollo: ABORT con motivo e riprova; opzione 12 dell'HELLO.
2. Ricevitore: HELLO «voce» senza risposta e segnalazione di sveglia; rifiuto dell'OFFER con ABORT (solo nodi).
3. Mittente: ABORT in ricezione; evento verso l'app; l'app riprova.
4. Nodo a due stati e simulatore.
5. Log di misura (M1-M6).
**Questa sezione fa partire il codice; i §1-14 restano la base.**


## 16. Mittente: ABORT in ricezione (16/12/2026, codice scritto)
- `Sender::onAbort` (`img_proto.h`): all'ABORT della **propria sessione** l'invio si ferma subito (`FAIL_ABORT`), senza altri frame; motivo e riprova si leggono con `Station::sendAbortReason()` / `sendAbortRetryS()`. Un ABORT di un'altra sessione si ignora. Prova: `tests/test_abort_mittente.cpp` (rifiuto all'OFFER, PIENO senza riprova, ABORT a metà trasferimento, ABORT di un'altra sessione).
- Ponte (`live_bridge.h`): evento **`E_ABORT` 0x96** `[obj(2), motivo, riprova]` prima dell'`E_DONE` fallito; il riepilogo `E_DIAG` ha il motivo 9.
- Pagina (`site/telefono.html`, `gestisciAbort`): riprova 0 = definitivo con il motivo; riprova N = aspetta N s + 0-20 % e rimanda lo stesso `C_BEGIN`; rinuncia dopo 3 interruzioni o 15 minuti; «Annulla» durante l'attesa ferma tutto.
- **Non provato su schede.** Manca ancora il lato nodo che *manda* l'ABORT «voce» (nodo a due stati) e l'app Android non ha prove proprie oltre alla pagina.

## 17. Nodo a due stati (16/12/2026, codice scritto, NON collegato)
- `firmware/v3/src/node_rest.h` (`RestMachine`): RIPOSO (R10) / VOCE (R5) / DATI (R10). Sveglia = HELLO R10 «voce»; tenuta 40 s (10-120 s, regolabile); scaduta la tenuta manda un **BEACON a R5** («torno a R10: al prossimo PTT serve la sveglia»: **le mobili in voce non ascoltano R10**), poi torna a R10 e manda il BEACON «sono a R10» per le mobili in Dati; chiamata a vuoto dopo 6 s senza START; sveglia durante una sessione dati = ABORT «voce» con riprova tenuta + 5 s; BEACON dell'ora a R5 ogni 10 minuti solo a riposo (uscita breve e ritorno); righe di log per M3 e M6.
- Prova: `tests/test_node_rest.cpp` (26 controlli, logica pura con un finto della radio). **Non è il simulatore a due stati con mobili e mezzo radio** del §15.5: quello (sveglia persa per collisione, voce ripetuta fra mobile e nodo vero) manca.
- **NON collegata** a `NodeRadio` e `main_nodo.cpp`: oggi il nodo riposa ancora a R5 e passa ai dati a richiesta (`docs/ascolto-gradini-turni-v3.md` §6). Il collegamento cambia il riposo del nodo e va fatto con calma, perché tocca il ripetitore della voce. Mai provato su schede.
- Mancano ancora: l'invio vero dell'HELLO «voce» dalla mobile al PTT e il tono di attesa; le righe di log M1, M2, M4, M5.
- **Correzione dell'autore (16/12/2026):** il BEACON di ritorno va mandato **a R5, prima di lasciare R5**. Lato mobile (da scrivere): sentito quel BEACON, la mobile segna «nodo a riposo» e al prossimo PTT manda la sveglia (HELLO R10 «voce»).

## 18. Lato mobile della sveglia (16/12/2026, codice scritto, NON collegato)
- **BEACON «torno a R10»** (`mesh_group.h`: `encBeaconLeaving` / `decodeBeaconLeaving`): 9 byte = BEACON da 7 + tipo 1 + tenuta in secondi. Il nodo lo manda **a R5** allo scadere della tenuta (§17). Le mobili con firmware vecchio lo scartano (accettano solo 7, 16, 18 byte). **Non c'è ancora il riferimento Python** del frame (`tools/`), solo C++.
- **`WakeTracker`** (`src/mobile_wake.h`): «Via nodo» sveglia al PTT se non si è sentito un RELAYED da più di una tenuta (40 s, o quella annunciata), o se si è sentito il BEACON «torno a R10». «Locale» non sveglia mai. Con la sveglia: tono di «pronto» e ritardo previsto circa 1,6 s (modello, **non misurato**). Conferma implicita: un RELAYED nei primi pacchetti; se non arriva entro 2 s, **una sola ripetizione**.
- Prova: `tests/test_mobile_wake.cpp` (21 controlli).
- **Manca il collegamento** al PTT di `main_mobile.cpp` (invio dell'HELLO R10 «voce» con `encHelloVoice`, cambio di gradino, tono, riconoscimento del flag RELAYED nei frame VOCE ricevuti, comando a tre posizioni nell'app) e al nodo (`RestMachine` che manda il BEACON con `encBeaconLeaving`). Mai provato su schede.

## 19. Simulatore a due stati con mobili e canale (16/12/2026)
`firmware/v3/tests/test_rest_sim.cpp` (19 controlli): il nodo (`RestMachine`) e due mobili (`WakeTracker`) su un canale simulato a due gradini. **Modello, nessuna misura su schede:** HELLO «voce» a R10 1,32 s, commutazione 0,15 s, pacchetto voce a R5 0,48 s con 0,5 s di pausa in cui il nodo ripete (RELAYED, 0,46 s), BEACON «torno a R10» 0,05 s; due frame sullo stesso gradino che si sovrappongono si perdono; chi trasmette non ascolta.
- **Passano:** sveglia riuscita e voce ripetuta (B sente il primo RELAYED 1-2 s dopo la sveglia); tenuta e BEACON a R5 di ritorno (B scopre che il nodo dorme e al PTT dopo sveglia); dentro la tenuta nessuna sveglia in più; sveglia persa e ripetizione (una sola); chiamata a vuoto; sveglia durante i dati (ABORT «voce», riprova 45 s); nessun nodo in zona (la voce parte lo stesso dopo 1,6 s; sveglia a ogni PTT oltre la tenuta).
- **Trovato dal simulatore:** due mobili che svegliano insieme si scontrano **due volte** (anche le ripetizioni, che avvengono alla stessa distanza dal PTT). **Serve uno scarto casuale (0-1,5 s) prima della ripetizione**: aggiunto `WakeTracker::setRepeatJitterS`. **Chi chiama deve impostarlo con un numero casuale** a ogni turno: oggi nessuno lo fa (non c'è ancora il collegamento al PTT).
- **Non coperto:** collisioni fra voce delle mobili e copia del nodo (il modello assume la pausa descritta in `voce-standard-v3.md`, da verificare in aria); più nodi nella stessa zona; BEACON dell'ora.

## 20. Collegamento di nodo e mobile (16/12/2026, codice scritto)
**Nodo** (`node_radio.h`, `main_nodo.cpp`):
- `NodeRadio::enableRest()` porta il nodo a due stati: a riposo la radio sta a R10 (modo Dati); la sveglia sentita (`NodeData::wakeCount`) fa passare a R5; la voce rinnova la tenuta (`voiceActive`); scaduta la tenuta esce il BEACON «torno a R10» **a R5** (`encBeaconLeaving`), poi si torna a R10; chiamata a vuoto dopo 6 s; i testi del dialogo a riposo escono a R10 (`sendTextR10`).
- **ABORT per voce:** se arriva una sveglia con una sessione dati aperta, l'ABORT (motivo 6, riprova tenuta + 5 s) **prende il posto della prossima risposta** (STATUS o rapporto della prova) della sessione, perché la mobile ascolta solo dopo le sue raffiche; il nodo aspetta fino a 4 s prima di passare a R5 (in quel tempo la voce è in ritardo). Provato nel simulatore: una prima versione con un solo ABORT subito non arrivava mai (la mobile stava trasmettendo).
- BEACON dell'ora: il nodo a riposo esce a R5 solo quando il ripetitore lo ha da mandare (`Repeater::timeBeaconDue`), e torna a R10 appena spedito o dopo 1 s.
- Comandi seriali `RIPOSO ON|OFF` (di base ON, vale dal riavvio) e `TENUTA <10-120>`; **dal 16/12/2026 anche nelle due pagine del nodo** (USB `configura.html` e rete di casa `nodo.html`: casella «Nodo a riposo a R10» e campo «Tenuta»), e nella riga `CFG` (`riposo=`, `tenuta=`). Serve il **nominativo** del nodo (`repMode` in `main_nodo.cpp`: la voce standard V3 è attiva appena c'è il nominativo); la spunta «Ripetitore isofrequenza» (radio → radio) non c'entra. Senza nominativo il nodo resta com'era.
- Prova: `tests/test_node_radio.cpp` (sveglia, voce, tenuta, BEACON a R5 di ritorno, chiamata a vuoto, ABORT per voce con la mobile vera che si ferma).

**Mobile** (`mobile_wake.h`, `voice_direct_board.h`, `main_mobile.cpp`):
- In **voce standard** il PTT premuto da 300 ms passa da `WakeSequencer`: se il nodo dorme manda l'HELLO R10 «voce» (`encHelloVoice`, il microfono sta fermo), torna a R5, aspetta 0,3 s e apre il turno. `RELAYED` sentito = nodo sveglio; BEACON «torno a R10» sentito = il nodo dorme.
- Comando `VVIA LOCALE|RADIO|RETE` (salvato; di base RETE): «Locale» non sveglia mai.
- **Non fatto:** ripetizione della sveglia a metà turno (richiede di interrompere la voce), scarto casuale `setRepeatJitterS` (nessuno lo imposta), tono di «pronto», comando a tre posizioni nell'app e nella pagina, BEACON «sono a R10» per le mobili in Dati (decisione 8).
- `voice_direct_board.h`, `main_mobile.cpp` e `main_nodo.cpp` **si compilano solo in CI**: il controllo vero è quello.
- **Niente di tutto questo è provato su schede.**

## 21. Avvisi della sveglia sulla mobile (16/12/2026, dopo la prima prova)
Prima prova su scheda (log dell'autore): la mobile parte e manda la sveglia a ogni PTT (`SVEGLIA del nodo: HELLO R10 «voce» 19 byte trasmesso`), ma **non c'era nessun avviso** (né bip né schermo) e **non si vede nessun RELAYED** (ogni PTT risveglia, anche a 7 s dal precedente: il nodo non rispondeva o non era aggiornato). Aggiunti:
- **Schermo:** «SVEGLIO IL NODO...» prima della trasmissione (che blocca il ciclo per 1,3 s; lo schermo si aggiorna prima) e «PARLA ORA» a sveglia finita.
- **Bip:** uno corto (700 Hz, 90 ms) all'inizio della sveglia; **tre crescenti** (500, 700, 900 Hz, 120 ms) a sveglia finita, poi 250 ms di quiete prima di riaccendere il microfono (il tono non deve entrare nel microfono). Frequenze e durate sono quelle proposte nello studio `tono-attesa-voce-v3.md`, **non misurate**.
- **Diario:** `[voce] il nodo e' SVEGLIO: sentita la copia RELAYED` la prima volta che si sente la copia del nodo dopo un silenzio.
Se nel log non compare mai quella riga, il nodo non ripete: controllare che il nodo abbia il firmware nuovo, il nominativo, e leggere nel suo log `[nodo] SVEGLIA: passo a R5`.
- **Prova da banco dei bip (senza nodo):** comando `VBIP` (o `VBIP PROVA`) suona i bip e mostra lo schermo della sveglia come in aria, senza trasmettere. `VBIP <f1> <f2> <f3> [durata ms] [pausa ms] [guardia ms]` li regola e li salva (di base 500 700 900 Hz, 120 ms, pausa 40 ms, guardia 250 ms; limiti 200-3000 Hz, 30-400 ms, 0-200 ms, 0-1000 ms). Serve a scegliere frequenze e guardia a orecchio prima della prova col nodo (decisioni ancora aperte in `tono-attesa-voce-v3.md`). **Non provato su scheda.**

**Correzione dei bip (16/12/2026, su indicazione dell'autore):** i tre bip crescenti **riempiono l'attesa** della sveglia (HELLO in aria 1,32 s + 0,3 s di assestamento del nodo = circa 1,6 s); **l'ultimo finisce proprio quando l'operatore può cominciare a parlare**. Prima il firmware suonava un bip corto, il vuoto e i tre bip *dopo* la sveglia: sbagliato. Ora la trasmissione dell'HELLO parte senza bloccare (`benchSendBegin / benchSendDone / benchSendEnd` in `radio_board.h`), i bip cadono a 0, a metà e alla fine dell'attesa (il terzo finisce a W = aria + assestamento), la radio torna a R5 appena finisce l'HELLO, poi 100 ms di quiete e il microfono riparte. Lo schermo dice «SVEGLIO IL NODO...» all'inizio e «PARLA ORA» al terzo bip. `VBIP` (da banco) suona la stessa sequenza senza trasmettere; `VBIP f1 f2 f3 [durata] [guardia] [assestamento]` la regola (di base 500 700 900 Hz, 120 ms, guardia 100 ms, assestamento 300 ms). **Non provato su scheda.**

## 22. I tre HELLO/BEACON di R10 e i dati via nodo senza dialogo a R5 (17/12/2026)
**Stato:** scritto e provato **sul PC**; **niente provato su schede**. Decisione dell'autore (17/12/2026): con il nodo a riposo a R10 l'invio via nodo parte con l'**HELLO a R10 per primo**; il messaggio a R5 resta **solo** come ripiego se il nodo è già in voce.

### 22.1 Tre scopi, tre frame (tutti a R10)
| Scopo | Frame | Risposta | Stato |
|---|---|---|---|
| Svegliare il nodo per la **voce** (→ R5) | HELLO con opzione **12** (`kOptVoice`) | nessuna | fatto (14-16/12/2026) |
| Aprire una sessione **dati** con il nodo | HELLO con opzione **13** (`kOptData`, vuota, 2 byte) | **ACK** = l'HELLO di risposta di sempre (con RSSI e SNR) | **fatto sul PC** (17/12/2026) |
| **Posizione** automatica (§ `docs/posizione-r10-v3.md`) | **BEACON** tipo 13, sottotipo 2, 15 byte, **non** un HELLO | nessuna | **predisposto** (codifica e decodifica, nessun comportamento) |
Perché la posizione non è un HELLO: a R10 il nodo a riposo è già in ascolto, quindi non c'è niente da svegliare. Un HELLO con la posizione sarebbe di 26 byte (1,65 s) contro i 15 del BEACON (1,155 s) e porterebbe capacità inutili.

### 22.2 Che cosa fa il nodo
- L'HELLO dati si distingue dalla sveglia (opzione 12) e dall'HELLO normale (`helloIsData`). Il ricevitore risponde con l'ACK come a ogni HELLO e **conta** l'HELLO dati (`dataHelloCount`, `dataHelloCall`).
- A riposo il guscio apre l'ascolto per quel nominativo (`Responder::openOnHello`, stato «Hold» come dopo un SÌ, attesa massima 120 s) **senza testo a R5**. Non apre se c'è già un dialogo o una sessione, se il nodo è occupato o se la SD ha meno di 1 MB liberi.
- **Tipo e dimensione non si sanno ancora** (stanno nell'OFFER): li controlla il ricevitore all'OFFER con l'ABORT con motivo di §15 (GRANDE, TIPO, OCCUPATO). **La quota del mittente si conta a oggetto arrivato** (con la dimensione vera). **Non verificato:** il rifiuto PIENO (SD piena) a metà strada; oggi solo l'ingresso con meno di 1 MB liberi.

### 22.3 Che cosa fa la mobile (via nodo, in modo Dati)
1. **Sonda a R10**: la radio resta a R10, un HELLO dati verso il nodo (`Sender::dataProbeFrame`), attesa dell'ACK **4 s**. Con l'ACK il nodo ha già aperto: l'invio parte dopo 0,3 s (non i 2,5 s del dialogo a R5).
2. **Senza ACK** (nodo in voce, che non ascolta R10): **testo a R5 + SÌ, come prima**, con tutti i suoi motivi di NO (PIENO, OCCUPATO, GRANDE, TIPO).
3. Costo del tentativo a vuoto: circa 4 s (accettato: «qualche secondo»). Una sola sonda, nessuna ripetizione.
4. L'HELLO dell'invio vero porta anche l'opzione 13, perché il nodo la riconosca anche senza la sonda.
- Codice: `src/frames.h` (`kOptData`, `helloIsData`), `src/img_proto.h` (Sender e Receiver), `src/data_dialog.h` (`Dialog`, `Carrier::probe*`), `src/node_responder.h`, `src/node_shell.h`, `src/node_radio.h`, `src/main_mobile.cpp` (`DlgCarrier::probe*`), `src/mesh_group.h` (`encBeaconPosition`). Prove: `tests/test_data_dialog.cpp` (sonda con ACK, senza ACK, NO dopo la sonda, annullo), `tests/test_node_radio.cpp` (nodo a riposo, oggetto via nodo senza testo, quota), `tests/test_mobile_wake.cpp` (frame).
- **Da provare su schede:** HELLO dati a R10 con il nodo a riposo; nodo in voce (ripiego a R5); log di entrambe.

### 22.4 Prima prova su schede (log dell'autore, 17/12/2026, firmware 56adbcf)
- **Funziona:** 6 invii di una foto via nodo senza dialogo a R5, tutti «motivo 0, 100 % confermato» (14, 73, 15, 81, 21, 17 s) e `ricezione finita: ok` sul nodo. La sonda a R10 prende l'ACK del nodo (RSSI −62…−64 dBm, SNR 8,5-9 dB). Il BEACON di posizione automatico è uscito due volte (`[posizione] BEACON di posizione inviato a R10`).
- **Difetto trovato:** un secondo invio **entro 30 s** dal precedente falliva: la sonda non otteneva l'ACK, il testo a R5 non è sentito dal nodo a riposo e dopo 28 s «il nodo non ha risposto». Causa: a sessione finita il nodo restava al gradino dei dati (R4) finché scattava «collegamento perso: ricerca» (30 s) e in quel tempo non sentiva R10. **Corretto:** `Station::returnToRendezvous`; il nodo a riposo torna a R10 appena finita la sessione e uscita la conferma finale; la mobile torna a R10 a fine invio. Provato sul PC (il test fallisce senza la correzione); da provare su schede.
- **Gradini FSK, causa trovata (17/12/2026):** nei due invii da 73 e 81 s (contro 15 s) un **MODE-ACK si è perso**. Il ricevitore passa al gradino nuovo dopo aver mandato l'ACK, sia che il mittente lo senta o no; le ripetizioni del MODE-SET che il mittente manda al gradino vecchio non le sente più nessuno, e la ricerca costa 30 s o più. Il log del nodo lo mostra: il nodo va R0 → R1 → R2 mentre la mobile resta a R1 e dopo 30 s «gradino R10, collegamento perso: ricerca». `test_ack_perso` (14/12/2026) lo misurava già: 3 ACK persi = 284 s contro 20 s.
- **Correzione (ramo `claude/fsk-ack-perso`, 17/12/2026):** dopo le tre ripetizioni del MODE-SET di sempre se ne prova **una quarta al gradino nuovo**: se il ricevitore c'è già, rimanda l'ACK e si continua senza ricerca. Un solo ACK perso passa da 60 s a 22 s (20 senza perdite); tre ACK persi da 284 s a 72 s.
- **Perché la quarta e non la terza:** la prima prova sostituiva la terza ripetizione. Se erano i primi due MODE-SET a non essere sentiti (disturbo), la terza al gradino vecchio avrebbe funzionato e al gradino nuovo no: nel simulatore 15 scenari su 27 diventavano più lenti. Con la quarta (le tre di prima restano) il costo nel caso peggiore è una prova in più, circa 4 s.
- **Simulatore a 134 scenari:** 21 cambiano tempo, **nessun esito**: 16 più veloci (−527 s in tutto), 5 più lenti (4 di circa 4 s; uno a −136 dBm che fallisce comunque e ci mette di più a rinunciare).
- **Il caso g121 che falliva:** il riferimento Python della ricerca non era stato aggiornato con il C++ del 13-14/12/2026 («dopo la ricerca si rinegozia il gradino»: la risposta all'HELLO alimenta la negoziazione). Il Python ripartiva dal vecchio comportamento. La differenza era nascosta perché nessuno scenario passava da lì; la nuova correzione ci passa. Allineato il Python: da solo non cambia nessun risultato del simulatore, e la conformità C++/Python passa su tutti gli scenari.
- **Prove:** `test_ack_perso` (un ACK perso, tre ACK persi), `test_protocol` (conformità), simulatori Python. **Da provare su schede.**

### 22.5 Misura del ciclo e della RAM (17/12/2026)
Su richiesta dell'autore, nodo e mobile scrivono ogni 60 s (la mobile anche a ogni fine invio) una riga `[misura] ciclo: massimo X ms, medio Y us, giri oltre 50 ms N su M; heap libero A, minimo B, blocco massimo C`. «Ciclo» = durata di un giro del loop **senza la pausa finale**: serve a vedere se le righe del diario sulla seriale (bloccanti a 115200 baud, circa 13 ms per 150 caratteri) ritardano la radio. Nucleo `src/loop_stat.h`, `tests/test_loop_stat.cpp`. **Non ancora letto su schede.**

### 22.6 Nodo piantato e fuori rete: guardiani e diagnosi (17/12/2026)
**Fatto (17/12/2026), compilato dalla CI, mai provato su schede.** Il nodo si è piantato (non in mappa, non nel router, riavvio a mano dal tasto). La causa NON è ancora nota. Ora il nodo ha:
- **Watchdog del ciclo** (`kLoopWdtS` = 60 s): se un giro del ciclo resta fermo per 60 s il nodo va in PANICO e si riavvia; **la seriale stampa dove era fermo**. Le operazioni lunghe (applicazione dell'OTA, creazione dell'area OTA sulla SD) alimentano il watchdog.
- **Guardiano del Wi-Fi** (`kWifiDeadS` = 600 s): se per 10 minuti non c'è un Wi-Fi vero (collegato **e con indirizzo IP**) il nodo si riavvia da solo, con la riga `[riavvio] nessun Wi-Fi valido da N s (...)`. Dopo 120 s avvisa con `[wifi] nessun Wi-Fi valido da N s`. Prima i tentativi di `docs/` v2 (ogni 20 s) continuavano per sempre senza mai arrendersi.
- **Causa dell'ultimo riavvio** a ogni avvio: `[avvio] causa dell'ultimo riavvio: ...` (tasto, panico, watchdog, brownout...) e, se era voluto dal nodo, `il riavvio precedente era voluto dal nodo: <motivo>`.
- **Log per trovare il blocco:** ogni richiesta alla pagina scrive `[web] <metodo> <indirizzo> (heap libero, blocco, minimo)` (l'ultima prima di un blocco); l'elenco della SD scrive i tempi (`SD: totale X ms, spazio usato Y ms` e `elenco SD: N oggetti, ... ms in tutto`); `[RAM] ATTENZIONE` ogni 10 s se il blocco più grande scende sotto 16 kB o l'heap libero sotto 30 kB; `[misura] ciclo` ogni 60 s.
- **Sospetti, non verificati:** `SD.usedBytes()` legge tutta la tabella FAT a ogni apertura della pagina (su una SD da 7,4 GB può durare secondi dentro il task della rete); le anteprime di molte foto; la RAM. I nuovi log dicono quale.
- **Limite:** un nodo già piantato non si aggiorna da solo (l'OTA vuole la rete): serve un riavvio a mano la prima volta.

### 22.7 La pagina del nodo non risponde, con Wi-Fi e ciclo sani (18/12/2026)
**Log dell'autore (14:27-14:30, firmware con archivio a parte):** ciclo massimo 9 ms, 0 giri lenti su 19896; heap libero 48.532 B, blocco massimo 34.804 B, **minimo 9.788 B** (all'avvio, 09:01, il minimo era 38.820 B); il nodo risolve il DNS del reflector (14:30:01: il Wi-Fi e la rete vanno); eppure la pagina dalla rete interna non risponde. Nessuna riga `[web] GET …` nel tratto visibile.
- **Lettura:** il nodo è vivo e in rete, ma in un momento la RAM è scesa a meno di 10 kB (probabilmente per molte connessioni insieme alla pagina); il server web può essere rimasto in uno stato in cui non accetta più connessioni, anche con la RAM tornata a 48 kB. **Causa non provata.**
- **Autocontrollo del server web** (`webSelfCheck`): ogni 60 s il nodo prova a collegarsi al proprio indirizzo, porta 80. Se non lo accetta scrive `[web] autocontrollo: il server NON accetta connessioni (N di 4)…`; al 2° tentativo riavvia il server web; al 4° si riavvia da solo (`[riavvio] il server web non accetta connessioni da 4 minuti`).
- **`[RAM] il minimo e' sceso a X byte (prima Y)`** (`ramWatch`): quando il minimo cala di almeno 2 kB scrive l'ultima richiesta web, il gradino radio e se c'è un invio. Dice **cosa ha mangiato la memoria**.
- **Non provato su schede.**
