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
