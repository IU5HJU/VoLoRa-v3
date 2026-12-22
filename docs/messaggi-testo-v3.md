# Messaggi di testo della chat: messaggio autonomo, non sessione dati (STUDIO del 22/12/2026)

**Stato:** studio, **nessun codice**, niente provato su schede. Nasce dai log dei CQ del 22/12/2026 (80-132 s per un testo da 8-21 byte: 20 s di avviso a R5, 53-104 s di ricerca del CQ, 4-5 s di negoziazione, 1-2 s di dati) e dalle decisioni dell'autore (IU5HJU) sotto.

## 1. Decisioni dell'autore (22/12/2026)
1. **CQ: nessun ACK.** Con 1 o 100 ascoltatori gli ACK sarebbero piu' complessi dell'invio. Due copie, e basta.
2. **Messaggio diretto: ACK obbligatorio.** Serve certezza di consegna.
3. **Prima trasmissione a R10 + copia a R5.** R10: mobile in Dati a riposo e nodo a riposo. R5: mobile in Voce standard e nodo in voce. E' la regola gia' usata dagli «avvisi» (`ascolto-gradini-turni-v3.md` §3).
4. **«Si puo' andare piu' veloci»:** se chi riceve sente anche la copia a R5 lo segnala; da quel momento la chat con quel corrispondente usa il gradino piu' rapido.
5. **Via nodo (in futuro):** il nodo e' a riposo a R10, il messaggio e' un'unita' con identificativo (copie a R5 se il nodo e' in voce).
6. **La chat puo' essere serrata o lentissima** (risposte dopo decine di minuti): nessuna sessione tenuta aperta, ogni messaggio e' autonomo come un pacchetto di voce.
7. **Risposta al quesito «ha ancora senso un invio dati?»: NO per i testi corti.** Restano oggetti/sessione dati per immagini, file, vocali e testi lunghi.

## 2. Perche'
- Una sessione dati ha un costo fisso di 25-130 s (avviso a R5 10/20 s, ricerca a calendario con attese 5-10-20-40-60 s, negoziazione, richieste a pezzi, conferma finale); un testo da 150 caratteri sta in **un frame**.
- Cio' che serve a un messaggio (identita', arrivare a chi ascolta, ACK e ritentativi, memoria breve del corrispondente) non richiede una sessione.
- Il CQ di gruppo costruisce un elenco di partecipanti per i **dati**: per un testo a tutti e' inutile (e costa 53-104 s).

## 3. Cosa c'e' oggi e cosa manca (verificato nei documenti e in `tools/frame_mesh.py`)
- Frame **TESTO (mesh 14/12)**: intestazione + nominativo (6) + posizione (7) + identificativo (1) + lunghezza (1) + testo; **fino a 167 byte**; due copie a 1 s; chi riceve scarta la seconda (stesso nominativo e identificativo entro 60 s, ultimi 8 invii).
- **Manca:** il destinatario, la richiesta di ACK, il frame di ACK, il campo «via nodo», gli **accenti** (oggi solo ASCII stampabile, senza graffe, 150 caratteri: «e'» invece di «è» non va per una chat italiana).

## 4. PROPOSTA di formato (da approvare, NON decisa)
**MSG** (nuovo sottotipo mesh, nome provvisorio): intestazione (2) + mittente (6) + **destinatario (6; tutti zero = CQ)** + posizione (7) + identificativo (1) + **flag (1)**: bit 0 «ACK richiesto» (sempre 0 per CQ), bit 1 «via nodo» (segue il nominativo del nodo, 6 byte), bit 2-3 «gradino di questa copia» (R5 / R10 / R11, per far sapere a chi riceve su quale ha sentito) + lunghezza (1) + **testo UTF-8** (al massimo circa 140 byte; i testi piu' lunghi restano oggetti). **ACK**: intestazione (2) + da (6) + a (6) + identificativo (1) + **gradini sentiti** (1: bit R5, R10, R11, copia 1/2) + RSSI (1) + SNR (1) = 18 byte.

## 5. Punti da decidere, uno alla volta
1. Formato del frame e dell'ACK (sopra).
2. Calendario dei ritentativi del diretto e quando rinunciare («non consegnato»): per esempio subito 2 copie, poi dopo 10 s, 30 s, 2 min, 10 min; con il telefono che resta in attesa o con la scheda che ritenta da sola.
3. Durata della memoria «come ti ho sentito» per corrispondente (la rubrica dei sentiti del nodo dura 10 minuti).
4. Copie a R11: una mobile in Dati e' fuori da R10 il 25 % del tempo (R10-R11-R10-R10): serve una copia a R11 dopo un primo ritentativo senza ACK.
5. Arbitro voce/dati: un testo in arrivo mentre la scheda trasmette voce o dati.
6. Che cosa mostra l'app: una spunta = trasmesso, due = ACK del destinatario, «al nodo» per il via nodo; la bolla dice quale gradino e' stato usato e se e' arrivato l'ACK.
7. Compatibilita': le mobili con il firmware vecchio non capiscono MSG; i testi lunghi o con altro tipo continuano come oggetti.
