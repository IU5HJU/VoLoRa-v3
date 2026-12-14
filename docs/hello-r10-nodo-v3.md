# Studio: nodo a riposo a R10 e chiamata di sicurezza «HELLO a R10» (14/12/2026)

**STATO: STUDIO, NON MATURO.** Nessun codice scritto, niente deciso, niente provato su schede. L'autore (IU5HJU) deve ancora ragionarci. I tempi sono un **modello** (commutazione 0,15 s = `kGuardS`), **non misurati**. Le durate in aria sono calcolate con `frameAirtimeS` (`estimate.h`).

Contesto: oggi il nodo sta a R5 (ripetitore della voce) e passa a R10 solo per i dati. Chi è lontano e raggiunge il nodo solo a R10 non lo trova. Come primo rimedio c'è la **finestra dati periodica** (10 s ogni 60 s, fatta il 14/12/2026, vedi `docs/ascolto-gradini-turni-v3.md`). Questo studio è l'alternativa: **invertire il riposo**.

## 1. L'idea

**A riposo**
- Il nodo sta a R10 e non fa niente.
- Tutte le mobili in voce stanno a R5. R10 lo usano solo per chiamare il nodo.

**Chi inizia a parlare (A), se non ha sentito il nodo da un po'**
1. HELLO a R10: la **chiamata di sicurezza**. R10 (−137 dBm) sente 15,5 dB meglio di R5 (−121,5 dBm): se la voce a R5 arriva, l'HELLO R10 arriva.
2. Subito dopo A passa a R5 e manda un **HELLO a R5**.
3. Poi parte la voce.

**Il nodo**
1. Sente l'HELLO R10 e passa a R5.
2. Sente l'HELLO R5 e capisce che la chiamata è vera.
3. Risponde con una conferma corta a R5.
4. Ripete la voce.

**Le altre mobili**
- Sentono R5, non R10.
- Nei pacchetti di voce (di A e ripetuti dal nodo) c'è un'informazione: «il nodo è sveglio, non serve più l'HELLO R10, resto sveglio ancora N secondi».
- Se per un po' non sentono il nodo, tornano a fare l'HELLO R10 (e dietro l'HELLO R5).

**Dati:** l'HELLO R10 è già la chiamata dei dati. Con il nodo fermo a R10 la mobile in Dati lo trova sempre, senza finestra. Serve solo un segno nell'HELLO: «voce» (il nodo passa a R5) o «dati» (resta a R10).

## 2. Perché l'HELLO R5 dietro è necessario

- Le **altre stazioni** non sentono R10: solo HELLO R5 e voce dicono loro che il nodo si è svegliato.
- Il **nodo** ha l'HELLO R10 come chiamata e l'HELLO R5 come conferma che A è passata a R5 con lui.
- **Errori di stima:**
  - Stazione crede il nodo addormentato, ma è sveglio: l'HELLO R10 va perso, l'HELLO R5 dietro funziona. Si perde solo 1,3 s.
  - Stazione crede il nodo sveglio, ma dorme: l'HELLO R5 non riceve conferma, allora ripiega sull'HELLO R10.
- Le stazioni devono quindi sbagliare dalla parte del «dorme»: il timer con cui una mobile smette di fidarsi dev'essere **più corto** del tempo in cui il nodo resta sveglio.

## 3. Tempi (modello)

Durata in aria:

| Frame | R10 | R5 |
|---|---|---|
| HELLO (17 byte) | 1,32 s | 0,026 s |
| HELLO con destinatario (27 byte) | 1,65 s | 0,033 s |
| Risposta del nodo (21 byte) | 1,48 s | 0,028 s |

Ritardo sul **primo pacchetto di voce** del primo traffico dopo un riposo:

| Passo | Tempo |
|---|---|
| Commutazione a R10 | 0,15 s |
| HELLO R10 | 1,32 s |
| Commutazione di A e del nodo a R5 | 0,15 s |
| HELLO R5 | 0,03 s |
| Guardia + conferma R5 del nodo | 0,18 s |
| Guardia prima della voce | 0,15 s |
| **Totale con conferma** | **circa 2,0 s** |
| **Totale se l'HELLO R5 vale come START** | **circa 1,65 s** |

- Il **CAD a R10** non è nel repository e non è stimato: va sommato.
- Se la conferma fosse la **risposta a R10** (1,48 s) il totale sarebbe circa 3,3 s: per questo la conferma conviene a R5.
- **HELLO perso:** attesa risposta circa 2,6 s (2 guardie + frame da 48 byte a R10) più un nuovo HELLO, circa +4 s per tentativo.
- **Turni successivi** con il nodo sveglio e il segnale noto: 0 s. In una conversazione l'HELLO si paga solo al primo turno.
- **Già presente oggi** (log del 09/12): scorta di ascolto circa 0,9 s e nominativo che compare circa 5 s dopo il PTT. I nuovi ritardi si sommano.

**Confronto con la finestra periodica:** la finestra costa 10 s di sordità alla voce ogni 60 s (17 %) e nessun ritardo sul parlato. L'HELLO a R10 costa circa 2 s a ogni inizio traffico dopo un riposo e nessun buco. Dipende dal traffico.

## 4. Il comando dell'app: «Locale» / «Via nodo»

**Cosa c'è oggi (letto nel codice, non verificato su schede):**
- **Voce via rete / solo radio** (`VRETE`, bottone «Voce via rete», bit 6 `kFlagRadioOnly` del frame voce): anche in rete = il nodo ripete e porta al reflector; solo radio = il nodo ripete in aria e basta. **In tutti e due i casi il nodo c'è.**
- Per gli oggetti: campo «Via nodo» e spunta NET (Internet): due comandi separati.
- Per la voce **manca il «locale»**.

**Proposta, un comando a tre posizioni:**

| Posizione | HELLO R10 | Ritardo primo turno | Effetto |
|---|---|---|---|
| **Locale** | mai | 0 s | Parlo alle mobili vicine, il nodo non si sveglia |
| **Via nodo, solo radio** | quando serve | circa 2 s | Il nodo ripete in aria |
| **Via nodo + rete** | quando serve | circa 2 s | Come sopra, più reflector |

Vantaggi del «Locale»: nessun ritardo, il canale R10 non è occupato, un nodo inutile resta a riposo.

## 5. Decisioni aperte

1. **Tempo di tenuta del nodo a R5** dopo l'ultimo pacchetto (proposta: 30 s, come l'identificazione). Più lungo = meno HELLO R10, ma nodo sordo ai dati più a lungo.
2. **Il nodo scrive nei pacchetti «rientro a R10 fra N s»**, così tutte le stazioni calcolano uguale. Da verificare se il frame voce ha bit liberi (nel byte 2 sono usati: START 1, LAST 2, RELAYED 0x20, RADIOONLY 0x40, PARITA' 0x80; **sembrano liberi 0x04, 0x08, 0x10, non verificato**).
3. **HELLO R5: frame a parte o fuso con lo START?** Fuso risparmia circa 0,35 s; a parte dà la conferma e evita le voci perse.
4. **Il nodo non risponde all'HELLO R10** (la risposta a R10 costa 1,48 s e non serve con la conferma a R5).
5. **Chiamata a vuoto:** se il nodo passa a R5 e non sente l'HELLO R5 entro pochi secondi, torna a R10.
6. **Mobili con firmware vecchio** e voce dal reflector: il nodo a R10 non le sente e non le ripete. Da accettare o no.
7. **BEACON del nodo a R5 ogni 10 minuti (ora):** il nodo deve uscire brevemente a R5 (circa 0,3 s di sordità a R10).
8. **Voce diretta fra mobili:** i cicli da 10 s a R10 restano; da verificare la sovrapposizione con il BEACON R10 del nodo.
9. **Due chiamate insieme:** gli HELLO R10 si sovrappongono, nessuna conferma a R5, nuovo tentativo a caso (come per il PTT).
10. **«Locale» con nodo già sveglio:** il nodo lo ripete lo stesso (A: costa niente) oppure un bit nuovo «non ripetere» lo evita (B). Proposta: A.
11. **Posizione di partenza** del comando: oggi si parte con «anche in rete»; «via nodo» di base costa 2 s al primo PTT.
12. **La mobile in «Locale» registra comunque** il segnale «nodo sveglio»?  Proposta: sì.
13. **Dati via nodo:** con il nodo a R10 la fase R5 del dialogo (TESTO «V3 …>…/N IMG 38KB» + SÌ) potrebbe sparire: l'HELLO R10 fa da chiamata e il SÌ/NO (spazio SD, tipo) passa nella risposta. **Non verificato nel codice.**

## 6. Che cosa c'è già e che cosa è nuovo

**Già nel codice:** HELLO R10 per i dati, HELLO con posizione opzionale (il nodo sa chi lo ha svegliato), flag RELAYED, il nodo che ripete la voce, `RadioOnly`.

**Nuovo:**
- il segno «voce» nell'HELLO;
- il riposo del nodo a R10 (inversione di quello di oggi);
- il timer di tenuta e il campo «nodo sveglio fino a…» nei pacchetti;
- la regola della mobile (HELLO R10 solo se il nodo non si è sentito da un po');
- il comando a tre posizioni nell'app e nella scheda.

## 7. Da misurare prima di decidere

- Il vero tempo di commutazione R5↔R10 del nodo e della mobile (log con i tempi dei passaggi di gradino).
- La durata del CAD a R10.
- Se il nodo, tornando dalla voce, ascolta R10 con la stessa affidabilità.
- Con quanto traffico di voce il nodo passa il tempo a R5.

## 8. Riferimenti

`docs/ascolto-gradini-turni-v3.md` (gradini, arbitro, finestra dati periodica), `docs/voce-standard-v3.md` (frame voce, flag), `firmware/v3/src/node_radio.h`, `firmware/v3/src/voice_repeater.h`, `firmware/v3/src/voice_direct.h` (flag), `firmware/v3/src/node_window.h`.

## 9. Indicazioni dell'autore, seconda giornata di studio (14/12/2026)

**Sono indicazioni, non decisioni:** lo studio resta aperto. Dove contraddicono i §3 e §5, valgono queste.

### 9.1 Che cosa dice l'autore
1. **Tempo reale:** la voce è tempo reale, quindi i ritardi vanno ridotti il più possibile.
2. **L'HELLO a R10 non ha ACK.** Dice solo al nodo «la mobile vuole passare alla voce». Argomento: R10 copre molto più di R5; se la mobile riesce a impegnare il nodo a R5, a R10 lo sveglia di sicuro.
3. **Dopo l'HELLO R10 segue il «classico HELLO a R5»** (cioè l'apertura normale della voce a R5) e la voce va come sempre, con **un bit in più** che avvisa le altre stazioni in ascolto del nodo che **non serve più svegliarlo**.
4. **Il ritmo di un QSO è dato dal TOT di 30 s** e da una pausa di cortesia di 3 o 5 s fra un turno e l'altro.
5. **Il nodo, svegliato, può restare in voce a lungo**, perché ogni invio di immagine è già preceduto da un messaggio a R5 in modo voce e solo dopo si passa a R10.
6. **Le finestre dati periodiche diventano superflue**: anche per i DATI vale lo stesso schema, il primo HELLO a R10 che dice al nodo di passare in DATI.
7. **Per un'immagine qualche secondo in più non pesa**, come per la voce.

### 9.2 Come l'ho capito (da confermare)
- **«Classico HELLO a R5» = l'apertura normale della voce standard, cioè lo START (pacchetto 0).** Oggi la voce standard non ha un HELLO a parte. Se è così, **non c'è un frame in più a R5**: il bit nuovo sta nello START e nei pacchetti seguenti. Se invece l'autore voleva un HELLO R5 a parte, costa 0,03 s e dà una conferma.
- **A riposo il nodo sta a R10, e R10 è anche il gradino di incontro dei dati.** Quindi chi chiama per i dati con un HELLO a R10 trova il nodo già pronto, senza «svegliarlo». L'HELLO dei dati mantiene la sua risposta (porta RSSI/SNR per la negoziazione). **Senza ACK è solo la chiamata «voce».**

### 9.3 Ritardo della voce (modello, non misurato)
Durata in aria a R10 calcolata con `frameAirtimeS`: **2-4 byte 0,83 s; 6-8 byte 0,99 s; 10 byte 0,99 s; 12-14 byte 1,16 s; 17 byte (l'HELLO di oggi) 1,32 s.** Il preambolo da solo vale circa 0,40 s: è il pavimento.

| Chiamata di sveglia | Calcolo | Ritardo sul primo pacchetto |
|---|---|---|
| HELLO di oggi (17 byte), senza ACK | 0,15 + 1,32 + 0,15 | **circa 1,6 s** |
| Frame di sveglia dedicato (≤ 4 byte: tipo + sigla del nominativo) | 0,15 + 0,83 + 0,15 | **circa 1,1 s** |
| Come sopra, con l'ACK a R5 (variante vecchia) | +0,35 | circa 1,5-2,0 s |

- Commutazioni da 0,15 s (valore del modello, **non misurato**); **il CAD a R10 non è incluso**, va sommato.
- **Il ritardo si paga una sola volta per QSO:** con TOT 30 s e pause di 3-5 s, un nodo che resta sveglio più di circa 35-40 s dopo l'ultimo pacchetto copre il QSO intero. Chi risponde sente la voce del primo con il bit «nodo sveglio» e non chiama.
- **Altre idee per ridurre il disagio** (nessuna misurata):
  - **Tono di «pronto»:** la mobile suona un bip quando il nodo è sveglio e si può parlare; l'operatore sa quando iniziare.
  - **Registrare durante l'attesa:** la mobile codifica quello che dici nei 1,1-1,6 s e lo manda dopo; il tuo parlato non si taglia, ma si sposta di quel tempo.
  - **Rinunciare al nodo** con «Locale» (ritardo 0).
- **Variante di gradino:** una sveglia a R9 (125 kHz SF10, −132 dBm) costerebbe circa 0,2 s in aria (4 byte), con 10 dB di margine su R5; a R8 circa 0,12 s, 8 dB. Ma **il nodo a riposo ascolta un solo gradino**: oggi R10 (incontro dei dati). Cambiarlo toccherebbe tutto il calendario. **Non consigliata ora.**

### 9.4 «Senza ACK» e come accorgersi che non ha funzionato
- La sicurezza dell'argomento riguarda il **bilancio di collegamento** (R10 sente 15,5 dB meglio di R5), non le **collisioni** (due mobili che chiamano insieme) né il nodo che sta decodificando altro.
- **Conferma implicita, senza tempo in più:** se il nodo si è svegliato, ripete i pacchetti con il flag RELAYED. La mobile che sta trasmettendo li sente nelle pause. Se dopo i primi pacchetti non sente la copia, può ripetere la sveglia a metà turno. Da provare in aria.
- **Chiamata a vuoto:** se il nodo passa a R5 e non sente un START entro pochi secondi, torna a R10 (decisione aperta 5 del §5).

### 9.5 Tempo di tenuta del nodo in voce
- **Minimo utile:** TOT 30 s + pausa 5 s + margine = **circa 40 s**. Con 40 s il nodo copre un QSO normale.
- **L'autore ammette tenute molto più lunghe** perché i dati passano comunque dal messaggio a R5. Vero **per chi sente il nodo a R5**.
- **Il buco:** una mobile **lontana** (solo R10) in Dati che vuole mandare un'immagine mentre il nodo è in voce **non sente R5** e il suo HELLO R10 cade nel vuoto. Attesa massima = tenuta rimanente + intervallo dei ritentativi (fino a 60 s ±20 %).
- **Rimedio che riusa codice già fatto (14/12/2026):** quando il nodo torna a R10 manda un BEACON «sono a R10» (come quello della finestra, `winIn = 0`) e la mobile in attesa **anticipa l'HELLO** (`windowHurried`, `medium.h`). L'attesa massima diventa la tenuta rimanente.
- **Da decidere:** la tenuta. Più lunga = meno risvegli; più corta = i dati lontani aspettano meno.

### 9.6 Le finestre dati periodiche
- Con questo schema **non servono**: il nodo a riposo è a R10 e la voce lo porta a R5 solo quando serve.
- **Tolte il 14/12/2026 su richiesta dell'autore** (nel firmware, nella pagina del nodo e nei test; la versione è nella storia di git, commit `c28b9ca`).
- **Resta** nella mobile l'anticipo dell'HELLO alla ricezione di un BEACON a finestra aperta (`windowHurried`): serve al BEACON di ritorno a R10 (§9.5).
- **Conseguenza:** finché l'inversione non è realizzata, un nodo in voce a R5 non sente una mobile che arriva solo a R10.

### 9.7 Dati, nello schema nuovo
- **Nodo a riposo a R10:** la mobile in Dati manda l'HELLO R10 (con risposta) e va avanti. **Niente fase R5** del dialogo.
- **Nodo in voce (tenuta):** la mobile **vicina** manda il TESTO a R5 e aspetta il SÌ, come oggi; la mobile **lontana** aspetta il BEACON di ritorno (§9.5).
- **La mobile in Dati non sa in che stato è il nodo** (non sente R5): deve provare in sequenza, HELLO R10 poi, se non risponde, il messaggio a R5. «Qualche secondo in più» per un'immagine è accettato dall'autore.
- **Il SÌ/NO del nodo** (spazio SD, tipo ammesso) oggi sta nel dialogo a R5; con l'HELLO R10 deve stare nella risposta o in un rifiuto dell'OFFER. **Non verificato nel codice.**

### 9.8 Da decidere (aggiunte al §5)
14. ~~Frame di sveglia dedicato di 4 byte (≈1,1 s) o HELLO esistente (≈1,6 s)?~~ **Indicazione dell'autore (14/12/2026): si usa l'HELLO esistente.** Ritardo del modello: **circa 1,6 s** sul primo pacchetto, una volta per QSO. Niente tipo di frame nuovo. Il segno «voce» va in un'opzione dell'HELLO (l'HELLO ha già il campo opzioni, `encHello(... opts, optsLen)`); **da definire: quale opzione e se la lunghezza resta 17 byte** (con le opzioni di destinatario arriva a 27 byte, 1,65 s). Il frame dedicato da 4 byte resta come ottimizzazione futura (−0,5 s).
15. L'**apertura a R5** è lo START con il bit nuovo (nessun frame in più) o un HELLO R5 a parte?
16. **Tenuta** del nodo in voce: 40 s, più lunga, o regolabile dalla pagina del nodo?
17. **BEACON di ritorno a R10** del nodo (per far anticipare l'HELLO alle mobili lontane): sì o no?
18. **Tono di «pronto»** e/o registrazione durante l'attesa nella mobile: sì o no?
19. ~~Finestre periodiche~~: **tolte il 14/12/2026** (indicazione dell'autore).

### 9.9 Impatto sul lavoro (stima di ampiezza, nessun codice)
- **Nodo:** stato a riposo a R10, passaggio R10→R5 su sveglia, tenuta, ritorno con BEACON, voce solo dopo la sveglia, BEACON dell'ora a R5 con uscita breve.
- **Mobile:** sveglia prima del PTT se il nodo non è «sveglio», bit nello START e nei pacchetti, timer di fiducia, comando «Locale / Via nodo», dialogo dati a due passi.
- **Protocollo:** tipo di frame o flag «voce» nell'HELLO, bit «nodo sveglio fino a…» nel frame voce (bit 2, 3 o 4 del byte 2, **non verificati liberi**).
- **Compatibilità:** le mobili con firmware vecchio non svegliano il nodo e non vengono ripetute.
- **Prove:** simulatore del nodo a due stati con le mobili del test `test_voice_repeater`; poi schede, **dopo aver misurato i tempi di commutazione e il CAD a R10**.

## 10. Sintesi del funzionamento e punti nuovi (14/12/2026, sera)

**Studio, niente deciso.** Qui sta la macchina a stati come si ricava dalle indicazioni dell'autore (§9) e ciò che da essa discende.

### 10.1 Stati del nodo
| Stato | Radio | Quando |
|---|---|---|
| **RIPOSO** | R10, ascolta | stato di base; qui girano anche i **dati** (R10 è il gradino di incontro) |
| **VOCE** | R5, ripetitore | entra con un HELLO R10 «voce»; resta finché sente voce, poi **tenuta** (proposta circa 40 s); poi torna a RIPOSO |
| **DATI** | gradino negoziato | sessione dati aperta da un HELLO R10 «dati» |

- **Chiamata a vuoto:** dopo la sveglia, se non sente uno START entro pochi secondi, torna a RIPOSO.
- **Dopo i dati** il nodo non «torna alla voce»: resta a RIPOSO (che è già R10). Più semplice di oggi.

### 10.2 Che cosa fa la mobile in voce
1. PTT. Se sa che il nodo è sveglio per più di circa 3 s: niente sveglia, parla.
2. Altrimenti (e con «Via nodo»): **HELLO R10 «voce»**, senza risposta; poi l'apertura normale della voce a R5 con il bit/campo «nodo sveglio».
3. Chi sente il bit **registra «nodo sveglio fino a…»**.
4. Con «Locale» non chiama mai il nodo.

### 10.3 Punti nuovi emersi (da discutere)
1. **Il BEACON del nodo a R5 diventa indispensabile, non facoltativo.** Un nodo a riposo a R10 è muto a R5: una mobile non sa che esiste. Solo il BEACON dell'ora a R5 (ogni 10 minuti, come oggi) può dire «ci sono, sono a riposo a R10, chiamami con HELLO R10». Costo per il nodo: una breve uscita a R5 (circa 0,3 s) ogni 10 minuti. La mobile ritiene «nodo noto» per circa 25 minuti.
2. **Zone senza nodo:** una mobile che non ha mai sentito un nodo non deve sprecare 1,6 s a ogni PTT. Regola: «Via nodo» chiama solo se un nodo è «noto» (punto 1); altrimenti parla direttamente.
3. **Priorità fra voce e dati nel nodo.** Se il nodo è in una sessione dati a R10 e arriva un HELLO R10 «voce» sullo stesso gradino: **la voce interrompe i dati** (il mittente ritenta, ma una sessione lenta può valere minuti) oppure **i dati finiscono prima** (la voce resta senza ripetitore fino a 60 s)? Oggi la voce ha la precedenza solo prima che i dati comincino. **Da decidere.**
4. **Il campo «nodo sveglio»** (**ATTENZIONE: i bit 2-4 NON sono liberi, verificato il 14/12/2026, vedi §14**): se i bit 2, 3 e 4 del byte dei flag del frame voce sono liberi (**da verificare**), tre bit bastano: valore 1-7 × 8 s = fino a 56 s; 0 = non so. Con una tenuta di 40 s bastano valori fino a 5. La stazione che lo sente usa il **valore arrotondato per difetto** e sbaglia dalla parte «dorme». Tenute più lunghe → unità più grande.
5. **Chi scrive il campo:** il nodo nei pacchetti ripetuti (autorevole, con la tenuta rimasta) e la mobile che ha appena svegliato il nodo nel proprio START (almeno la tenuta intera). Così lo sanno anche le stazioni che sentono solo la mobile.
6. **Due nodi nella stessa zona e sulla stessa frequenza:** un solo HELLO R10 li sveglia tutti e due; poi si applica l'elezione di sempre (`docs/voting-isofrequenza.md`, ritardo per qualità).
7. **Interferenza della sveglia su una voce locale in corso:** l'HELLO R10 dura 1,3 s e il CAD a R10 non vede la voce a R5. Se due mobili parlano in «Locale» a R5 e una terza sveglia il nodo, la sveglia può disturbare la loro ricezione (la reiezione fra SF12/125 kHz e SF7/250 kHz **non è misurata**). Mitigazione possibile: la mobile fa un CAD a R5 prima di mandare la sveglia.
8. **Voce e dati hanno regole diverse sull'ACK:** l'HELLO R10 «dati» ha la risposta (porta RSSI/SNR per la negoziazione); l'HELLO R10 «voce» no. Il nodo distingue dall'opzione.
9. **Il nodo non ripete mai senza sveglia o tenuta:** una voce a R5 che il nodo a riposo non sente è persa per il nodo (ma le mobili vicine la sentono). Firmware vecchi e voce dal reflector: solo quando il nodo è già sveglio.

### 10.4 Ordine consigliato per le decisioni
1. Tenuta del nodo in voce (16) e campo «nodo sveglio» (3 bit × 8 s, punto 4).
2. Apertura a R5 = START con il bit (15).
3. Priorità voce/dati (punto 3).
4. BEACON R5 e regola «nodo noto» (punti 1-2), BEACON di ritorno a R10 (17).
5. Tono di «pronto» (18).
6. Poi **misure su schede** (commutazione, CAD a R10, reiezione) e solo dopo il simulatore a due stati.

## 11. Priorità: la voce vince sui dati sempre (indicazione dell'autore, 14/12/2026)

**Indicazione:** se il nodo sta facendo dati e arriva una chiamata «voce», **vince la voce**. Lo studio resta aperto.

### 11.1 Limite fisico trovato (il nodo ha una radio sola)
- Il nodo sente l'HELLO R10 «voce» **solo se in quel momento ascolta R10**.
- **Sessione dati a R10:** la sente (stesso gradino) tra un frame e l'altro, salvo collisione. La voce può vincere.
- **Sessione dati a un altro gradino** (R0-R9, quasi sempre dopo la negoziazione): la radio è su quel gradino, **non sente né R10 né R5**. La voce non può vincere finché la sessione non finisce o non si torna a R10.
- Durata di una sessione per 20 kB (`scala-modi.md`, senza conferme né ritrasmissioni): R5 16 s, R6 28 s, R7 49 s, R8 98 s, R9 3 min, R10 12 min. Oggetti fino a 64 kB (`NodeData::kMaxObject`) sono circa 3,2 volte più lunghi.
- Quindi «voce sempre» è garantito **solo a R10 e ai confini della sessione**.

### 11.2 Come renderla vera (opzioni, nessuna scelta)
- **A. Ascolto di R10 a intervalli durante la sessione.** Nodo e mittente tornano a R10 per circa 2 s ogni N secondi (accordato nella negoziazione). La voce attende al massimo N s. Costo: parte del tempo dei dati. Complicato.
- **B. Sessioni a pezzi.** L'oggetto si manda in sessioni brevi (per esempio fino a 20-30 s di aria) con ritorno a R10 fra una e l'altra. Più semplice, ma serve la ripresa dell'oggetto (oggi `NodeData::stop()` cancella il file a metà).
- **C. Limite alla durata dei dati** sul nodo (oggetti piccoli, o solo gradini veloci): la voce attende al massimo quel tempo.
- **D. Nessun intervento:** la voce vince solo dove il nodo la sente. Il mittente di dati lento blocca la voce per minuti.

### 11.3 Quando la voce interrompe i dati
- **Il mittente dei dati non lo sa:** continua a mandare frame a un nodo che è passato a R5. Prima di lasciare R10 il nodo può mandare un frame breve «interrotto per voce, riprova fra N s» (circa 0,8-1 s a R10), che però **allunga di circa 1 s** la sveglia della voce solo quando c'era una sessione.
- **L'oggetto a metà:** oggi il nodo butta il file incompleto. Con la voce che interrompe, conviene tenere i pezzi ricevuti e riprendere (la busta dell'OTA ha già una ripresa, gli oggetti no).
- **Il mittente** oggi aspetta fino a 900 s (`kGiveUpS`) prima di arrendersi: va ridotto o informato.

### 11.4 Da decidere
20. Quale opzione fra A-D (o una combinazione)?
21. Il nodo manda il frame «interrotto per voce» o resta in silenzio?
22. Si tengono i pezzi ricevuti per riprendere?

### 11.5 Risposte dell'autore (14/12/2026) — indicazioni, studio ancora aperto
- **20 → D: nessun intervento.** La voce vince solo dove il nodo la sente (sessione a R10, confini della sessione, RIPOSO). Una sessione dati a un gradino diverso da R10 non viene interrotta e può bloccare la voce per la sua durata (da secondi a minuti, §11.1). **Il rischio è accettato dall'autore.**
- **21 → sì:** quando la voce interrompe i dati, il nodo manda il frame breve «interrotto per voce, riprova fra N s» prima di lasciare R10 (circa +1 s alla sveglia, solo se c'era una sessione).
- **22 → sì:** i pezzi di oggetto già ricevuti si tengono e la sessione riprende da dove era arrivata. **Serve codice nuovo** (oggi `NodeData::stop()` cancella il file incompleto): ripresa lato nodo e lato mittente.
- **Conseguenza da ricordare:** con D il frame «interrotto» esiste solo nei casi in cui il nodo ha sentito la chiamata; negli altri il mittente trasmette nel vuoto fino al ritorno del nodo, e la ripresa (22) gli evita di ricominciare da capo.

## 12. Risposte dell'autore sulle decisioni 15-18 (14/12/2026) — indicazioni, studio ancora aperto
- **15 → solo START con il bit.** Nessun HELLO R5 a parte: l'apertura normale della voce a R5 porta il campo «nodo sveglio». Risparmio circa 0,35 s. **Da verificare:** i bit 2, 3 e 4 del byte dei flag del frame voce sono liberi?
- **16 → tenuta lunga, 2-5 minuti** (non 40 s). Conseguenze da tenere presenti:
  - **Il campo «nodo sveglio» a 3 bit** richiede un'unità grande: con 40 s per passo (valori 1-7) arriva a 280 s (circa 4,7 minuti); con 30 s a 210 s. L'arrotondamento per difetto fa sì che la stazione creda il nodo addormentato fino a un'unità prima: manda una sveglia inutile (1,3 s a R10, innocua).
  - **Le mobili lontane che vogliono mandare dati** (sentono solo R10) aspettano **fino alla tenuta rimasta, cioè fino a 2-5 minuti**, poi il BEACON di ritorno (17) fa anticipare l'HELLO. Per un'immagine l'autore ha detto che qualche secondo in più non pesa: **qui sono minuti**, da riconsiderare se capita spesso. Con la regola «voce vince sempre» (§11, opzione D) non c'è altro rimedio.
  - **Il nodo resta sordo a R10** per tutta la tenuta dopo ogni QSO.
  - **Regolabile** dalla pagina del nodo (proposta, non chiesto).
- **17 → sì, BEACON del nodo a R5 ogni 10 minuti** («a riposo su R10, chiamami con HELLO R10»); **«Via nodo» chiama solo se il nodo è «noto»** (sentito negli ultimi circa 25 minuti). Il nodo esce a R5 per circa 0,3 s ogni 10 minuti.
- **17b → sì, BEACON «sono a R10»** quando il nodo torna a RIPOSO (`winIn = 0`), per far anticipare l'HELLO delle mobili in attesa (riusa `windowHurried`).
- **18 → tono di «pronto»** quando il nodo è sveglio e si può parlare. Niente registrazione durante l'attesa.
- **Ancora aperte:** il campo e l'unità del «nodo sveglio»; il tipo/opzione dell'HELLO «voce»; frame «interrotto per voce» e ripresa degli oggetti (§11.5, da definire); misure su schede (commutazione R5↔R10, CAD a R10, reiezione); poi simulatore a due stati.

## 13. Tenuta accorciata a 40 s (indicazione dell'autore, 14/12/2026)
- **16 (corretta): tenuta del nodo in voce = 40 s** dopo l'ultimo pacchetto (TOT 30 s + pausa 5 s + margine). Sostituisce i 2-5 minuti del §12.
- **Dati da lontano:** attesa massima = tenuta rimasta, **al massimo 40 s**, poi il BEACON di ritorno a R10 fa anticipare l'HELLO (17b). Torna a «qualche secondo» come ipotizzato dall'autore.
- **Campo «nodo sveglio» a 3 bit:** unità da 8 s (valori 1-5 bastano per 40 s, 1-7 fino a 56 s); arrotondamento per difetto, errore massimo 8 s. **Bit 2, 3, 4 ancora da verificare.**
- **Regolabile dalla pagina del nodo: sì** (indicazione dell'autore, 14/12/2026). Valore di partenza 40 s.
- **Il nodo resta sordo a R10 per 40 s dopo ogni QSO**, non per minuti.

## 14. Verifica del byte dei flag del frame voce (14/12/2026, solo lettura del codice)
**Risultato: i bit 2, 3 e 4 NON sono liberi.** Le ipotesi dei §9, §10, §13 («sembrano liberi») erano sbagliate.

### 14.1 Come è fatto il byte 2 del frame VOCE 14/13 (`voice_direct.h`, `voice_std.h`)
| Bit | Valore | Significato |
|---|---|---|
| 0 | 0x01 | START |
| 1 | 0x02 | LAST |
| 2-4 | 0x1C | **modo Codec2 (3 bit, `kModeShift = 2`)**: nella voce standard è sempre 0 (`kMode`) |
| 5 | 0x20 | RELAYED (copia del ripetitore) |
| 6 | 0x40 | RADIOONLY (solo radio, non in rete) |
| 7 | 0x80 | PARITA' (frame di parità XOR) |
- Il decodificatore della voce standard **scarta** un frame con modo diverso da 0 (`dec`: `return f->v.mode == kMode`). I bit 5 e 6 sono invece mascherati prima.
- Il frame di parità richiede i bit 0-4 a zero (`isParity`: `!(b[2] & 0x1F)`).
- Nel START (22 byte di intestazione) **tutti i campi del rapporto sono usati**: `lossPct`, `proposed` (= modo), `heard`. Il rapporto è regola fissa del progetto: non si toccano.

### 14.2 Opzioni per far sapere «il nodo è sveglio» (nessuna scelta)
1. **Bit 2-4 della voce standard** (il modo è fisso a 0, quindi sono «riservati a zero»): si maschera il campo come RELAYED e RADIOONLY, si accetta nel decoder e nei frame di parità. **Costo:** il firmware **già caricato** scarta i frame con il campo diverso da 0: le mobili e i nodi vecchi non sentirebbero la voce dei nuovi mentre il nodo è sveglio. Richiede aggiornare tutte le schede.
2. **Nessun bit nuovo: RELAYED è già il segnale.** Una stazione che sente un frame RELAYED sa che **il nodo è sveglio adesso**; la tenuta (40 s, o il valore regolato) è annunciata nel BEACON del nodo a R5. «Sveglio fino a» = ultimo RELAYED sentito + tenuta. **Costo:** chi sente solo il mittente lontano e non il nodo non sa nulla e manda una sveglia inutile (1,3 s a R10, innocua; 1,6 s di ritardo).
3. **Frame del nodo a parte** (per esempio il frame NODO 14/8 o un TESTO) mandato dal nodo appena sveglio, con «sveglio fino a». **Costo:** circa 0,03 s di aria a R5 per sveglia; nessun cambio ai frame voce.
4. **Estendere il START con un byte:** sconsigliato, sposta l'inizio dell'audio e i decoder vecchi decodificano rumore.
- **Mia lettura:** l'opzione 2 non tocca il formato e dà già il 90 % del risultato; si può aggiungere la 3 o la 1 dopo.

### 14.3 Da decidere
23. Quale opzione per il segnale «nodo sveglio»? (con l'opzione 1 si aggiornano tutte le schede insieme.)

### 14.4 Scelta dell'autore (14/12/2026): RELAYED è già il segnale (opzione 2)
- **23 → opzione 2.** Nessun bit nuovo e nessuna modifica ai frame voce. Una stazione che sente un frame **RELAYED** sa che **il nodo è sveglio adesso**; «sveglio fino a» = **ultimo RELAYED sentito + tenuta**. La tenuta (40 s, regolabile) la annuncia il BEACON del nodo a R5.
- **Sostituisce** il «campo a 3 bit × 8 s» dei §10.3 punto 4, §13 e §9.9. Nessun problema di compatibilità con le schede già caricate.
- **Limite noto, accettato:** chi sente solo il mittente lontano e non il nodo non sa che è sveglio e manda una sveglia inutile (1,3 s a R10, innocua; 1,6 s di ritardo sul suo primo PTT dopo più di 40 s).
- **Da definire:** dove sta la tenuta nel BEACON del nodo (campo o byte), e il valore da usare finché non si è sentito un BEACON (40 s).
- **Dopo, se serve:** il frame del nodo a parte (opzione 3) per chi non lo sente, oppure i bit 2-4 (opzione 1), con aggiornamento di tutte le schede.
