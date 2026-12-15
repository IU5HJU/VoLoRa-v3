# Studio: il tono di attesa del primo PTT e il microfono (15/12/2026)

**STATO: STUDIO.** Nessun codice scritto. Serve all'HELLO R10 di sveglia (`docs/hello-r10-nodo-v3.md`): al primo PTT, se il nodo non è già sveglio, la mobile aspetta circa 1,6 s e poi dice all'operatore «parla». Domanda dell'autore: **come lo dice senza finire nel microfono?** Tono voluto: **3 bip da grave ad acuto, al massimo 1 secondo.**
Tutto quello che segue sul microfono è **letto nel codice** (`third_party/VoLoRa-v2/src/audio_io.cpp`, `lib/voicecore/preroll_mic.h`, `audio_frontend.h`, `firmware/v3/src/voice_direct_board.h`); i tempi sono calcolati dalle costanti del codice, **non misurati sulle schede**.

## 1. Come funziona il «ciclo del microfono» oggi
- **Il microfono è sempre acceso.** Il task di cattura (`captureLoop`) legge un frame da 40 ms alla volta **anche con il PTT rilasciato**, lo passa al filtro passa-alto e all'**AGC**, e lo mette in un anello (`PrerollMic`).
- **Pre-roll di 200 ms** (5 frame): l'anello tiene gli ultimi 200 ms; alla pressione del PTT (`mic().start()`) quei 200 ms vengono trasmessi per primi, «così la prima sillaba non si perde». Capacità dell'anello: 32 frame (1,28 s): oltre, i frame vecchi si perdono.
- **AGC sempre in funzione:** bersaglio −24 dBFS, guadagno da −20 a +36 dB, soglia di rumore −70 dBFS (`VMIC`). Con un segnale forte il guadagno **scende in fretta** (attacco 0,6 per frame); quando il segnale cala **risale piano** (rilascio 0,15 per frame, circa 270 ms di costante di tempo); sotto la soglia di rumore il guadagno non sale e si avvicina a +12 dB in circa 2 s.
- **PTT oggi** (`handlePtt`): alla pressione parte il microfono; il PTT deve restare premuto 300 ms (`kPttHoldS`) per non confondere un clic con una trasmissione; poi START e pacchetti.
- **I bip** (`AudioIo::beep`): onda sinusoidale con 5 ms di dissolvenza, ampiezza 0,25 del fondo scala moltiplicata per il volume (mai sopra 0 dB), **scrittura bloccante** sull'I2S fino a 600 ms. Bip già usati: 1000 Hz 50 ms a fine trasmissione («roger»), 800 Hz 40 ms a fine ricezione, 300 Hz 150 ms PTT rifiutato.
- **Altoparlante e microfono sono vicini** (scheda e prova su basetta: MAX98357A e INMP441): il suono dell'altoparlante rientra nel microfono. Quanto, non lo so.

## 2. Dove il tono può entrare nel microfono (quattro strade)
1. **Anello acceso durante l'attesa.** Se si lascia `mic().start()` alla pressione (come oggi), l'anello registra tutta l'attesa di circa 1,6 s, **tono compreso**, e alla fine trasmette roba vecchia (e supera l'anello da 1,28 s).
2. **Pre-roll.** Se il microfono parte meno di 200 ms dopo la fine del tono, i 200 ms di pre-roll contengono **la coda del tono**: l'altra mobile sente un bip all'inizio del turno.
3. **AGC.** L'AGC vede il tono rientrato dall'altoparlante: se è sopra la soglia il guadagno **scende subito** e, quando l'operatore parla, risale in circa mezzo secondo: **le prime parole escono basse**. Stima dal codice, per un tono che abbassa il guadagno di 20 dB: circa 0,5 s per tornare a 3 dB dal valore giusto.
4. **Tono dentro il tempo morto.** Un bip bloccante da 440 ms ferma il giro principale (radio, Bluetooth) per quel tempo.

## 3. Logica proposta (da discutere, niente è deciso)
**R1. Microfono fermo durante l'attesa.** In sveglia il `mic().start()` **non** parte alla pressione: parte **dopo il tono e dopo una guardia**. Così l'anello non registra né l'attesa né il tono (strada 1).
**R2. Il tono: 3 bip crescenti, in totale 0,44 s.** Proposta: 500, 700 e 900 Hz, 120 ms ciascuno con 40 ms di pausa fra l'uno e l'altro (totale 440 ms, ben sotto il secondo). Diversi dai bip che ci sono già (il «roger» è 1000 Hz da 50 ms, il rifiuto è un solo bip grave): una terna crescente non si confonde con niente.
**R3. Guardia dopo il tono: almeno 250 ms** prima di `mic().start()`: 200 ms di pre-roll più circa 50 ms perché il suono si spenga nella stanza (strada 2). Senza toccare i file della v2.
**R4. AGC (strada 3), due vie:**
  - **Via semplice:** tono a volume basso, tale che rientri nel microfono **sotto la soglia di rumore** (−70 dBFS): allora l'AGC lo ignora. Si decide dopo una misura (§5).
  - **Via sicura:** un **blocco dell'AGC** durante il tono (il guadagno non cambia finché suona). Richiede una piccola aggiunta a `AudioIo`/`AudioFrontEnd`, cioè **un file della v2**: la v2 non si tocca, quindi la modifica starebbe in una copia nel V3. **Da decidere se serve.**
**R5. Tono senza bloccare.** Tre bip separati, uno per giro del ciclo principale (il più lungo blocca 120 ms), non una sequenza unica da 440 ms (strada 4). La mobile in Dati ha già un suonatore a parte (`key_beep.h`); in voce il bip è bloccante.
**R6. Solo quando serve.** Il tono e l'attesa ci sono **solo** se si sveglia il nodo. Nodo già sveglio (RELAYED sentito di recente): PTT come oggi, nessuna attesa, nessun tono. «Locale»: come oggi.
**R7. OLED e app durante l'attesa:** riga «ATTENDI NODO…» alla pressione (dopo i 300 ms di tenuta); riga «PARLA» al tono. Se si rilascia il PTT durante l'attesa: niente trasmissione (come un clic).

## 4. Tempi (modello, **non misurati**)
| Istante dalla pressione | Cosa succede |
|---|---|
| 0,00 s | PTT premuto, microfono **non** avviato, OLED «ATTENDI NODO…» solo dopo la tenuta |
| 0,30 s | tenuta di 300 ms superata: la radio passa a R10 (0,15 s) |
| 0,45–1,77 s | HELLO R10 (1,32 s) |
| 1,77–1,92 s | radio a R5 |
| 1,92 s | START piccolo a R5 (nominativo e posizione), il nodo ripete |
| 1,92–2,36 s | **tono: 3 bip (440 ms)** |
| 2,36–2,61 s | guardia 250 ms |
| **2,61 s** | `mic().start()`: l'operatore parla |

- **L'attesa percepita è circa 2,6 s dalla pressione** (oggi 0,3 s), non 1,6 s: ci sono i 300 ms della tenuta e circa 1 s fra HELLO, commutazioni, tono e guardia. Il CAD a R10 non è incluso.
- **Si può accorciare** facendo partire il tono mentre la radio sta ancora passando a R5 (guadagno circa 0,15 s) o riducendo la guardia, **ma dopo la misura del §5**.
- **Chi risponde** nella stessa conversazione non aspetta niente (nodo già sveglio).

## 5. Da misurare prima di scrivere codice
Sulla scheda c'è già il comando **`TONI`**: suona dei toni a un volume fisso e stampa per ogni frequenza `base=…` (livello del microfono con l'altoparlante zitto) e `tone=…` (livello mentre suona). **La differenza è quanto il tono rientra nel microfono.** Servono quindi, sulla mobile vera e al volume che usi:
1. `TONI`, con le frequenze 500, 700, 900 Hz (oggi la prova usa le sue): `base`, `tone` e il confronto con la soglia di rumore (−70 dBFS, `VMIC`).
2. Se `tone` è sotto la soglia: via semplice (R4). Se è sopra: stima della discesa del guadagno e decisione sul blocco AGC.
3. Prova a orecchio: bip, 250 ms, PTT; sull'altra mobile **non** deve sentirsi il bip e le prime parole non devono essere basse.
Poi si fissano guardia e volume del tono.

## 6. Decisioni aperte per l'autore
1. Frequenze e durata del tono (proposta 500-700-900 Hz, 3 × 120 ms con 40 ms di pausa = 440 ms).
2. Guardia dopo il tono (proposta 250 ms).
3. Blocco dell'AGC: sì/no (richiede una copia modificata di un file della v2, dopo la misura).
4. Il tono segue il volume dell'utente o ha un volume suo.
5. Righe dell'OLED («ATTENDI NODO…», «PARLA») e se la pagina dell'app le mostra.
