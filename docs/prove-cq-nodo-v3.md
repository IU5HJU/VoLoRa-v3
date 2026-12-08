# Prove su schede: CQ di immagini con un nodo e più mobili in copertura

> **Nota del 08/12/2026 — la voce V2 è abbandonata nel firmware V3.** L'avviso in voce V2 della prova Q2 e il comportamento «Mobile in Voce V2 / Voce V3» della Q15 vanno rifatti con i testi V3 (TESTO 14/12) e con il passaggio a caldo fra le due voci. Vedi [voce-standard-v3.md](voce-standard-v3.md) (voce standard, voce diretta, ripetitore del nodo) e [compatibilita-v2.md](compatibilita-v2.md). Quello che segue, dove parla della voce V2, è **storico**.


*06/12/2026. Studio: **nessuno di questi casi è stato provato su schede**; i numeri di riferimento vengono dal simulatore (modello semplice, livelli fissi, nessun terminale nascosto) e sono da confermare o smentire in aria. Complementa P3/P3b di [piano-prove-schede-v3.md](piano-prove-schede-v3.md).*

## Principio deciso dall'autore (06/12/2026)
**Il CQ è per chi in quel momento è in ascolto.** Il nodo in copertura è un **alleato nella consegna** (arriva anche a chi non sente il mittente: terminali nascosti, mobili più lontane), **non un archivio**: un CQ **non si conserva sulla SD, non si ripete come un punto-punto fallito** e **non occupa il canale dopo la consegna**. Le mobili possono spostarsi dopo la negoziazione: la copertura misurata all'inizio non vale per tutta la sessione.
Questo **sostituisce** ciò che le specifiche del nodo dicevano del CQ (conservarlo sulla SD per chi non era in ascolto, Road10 punto 2). La consegna differita con ritentativi a scalare vale solo per gli oggetti **punto-punto o via nodo** con destinatario nominato (Road12).

## Allestimento
- 4 mobili (A mittente, B, C, D) e il nodo N (`nodo_t3`, politica «solo su richiesta»); opzionale E come **terminale nascosto** (sente N ma non A).
- Ogni scheda: `CALL` diverso, stessa frequenza, `LOG CLEAR` prima di cominciare; log di tutte le schede salvato per ogni caso. Orologio: GPS o NTP, oppure beacon.
- Per variare la copertura senza spostarsi: **attenuatori da 10-30 dB** sull'antenna di B/C/D, in aggiunta alla distanza.
- Oggetto di prova: 5000 B (confrontabile col simulatore), poi 38 KB.

## Misure da registrare in ogni caso
Tempo dall'avviso all'ultimo STATUS; chi ha l'oggetto completo; gradino scelto e perché; pezzi ritrasmessi; **trasmissioni di N** e di ciascuna mobile; **secondi di canale occupato dopo l'ultimo STATUS** (deve essere 0 salvo il passaggio alla voce); file scritti sulla SD di N (**deve essere nessuno** per un CQ); voce persa.

## Casi
| # | Caso | Atteso | Note |
|---|---|---|---|
| Q1 | **Base senza nodo**: A, B, C, D, N spento | come P3: tutti e tre hanno l'oggetto, nessuno risponde fuori slot, circa 70-80 s a -100 dBm (modello) | riferimento per gli altri |
| Q2 | **Avviso in voce V2** «V3 A>CQ IMG 38KB 20S»: B preme PTT (SÌ), C volume (NO), D non fa nulla | B passa ai dati; C e D restano in voce; A passa ai dati dopo 20 s | prova anche la lettura del testo su una scheda v2 vicina |
| Q3 | **Tutte in ottima copertura con N presente** | consegna a B, C, D; **N non scrive nulla sulla SD**; **dopo l'ultimo STATUS il canale è libero** (N non ritrasmette) | **verifica il principio**: oggi il risponditore del nodo riserva quota e apre la finestra per il CQ come ricevente: va corretto |
| Q4 | **Mobile che si indebolisce dopo la negoziazione** (+20 dB di attenuazione su C a metà invio) | A non ferma gli altri; C esce dopo 3 finestre senza risposta; B e D completano; nessun blocco | gradino scelto all'inizio: si può solo abbassare |
| Q5 | **Mobile che si rinforza o ritorna** dopo l'uscita | non rientra nel gruppo in corso; nessuna ritrasmissione automatica a chi era uscito | il recupero è il ritentativo dell'operatore (Q10) |
| Q6 | **Terminale nascosto E**: sente N ma non A | **da decidere** come lo serve N (§ «Da decidere»); senza aiuto di N: E non riceve e non disturba | caso chiave dell'alleanza |
| Q7 | **Nodo alleato**: una mobile debole (D, -10 dB) con N che la serve | D completa prima che senza N; nessuna trasmissione di N dopo che tutti i partecipanti hanno finito | dipende dalla decisione |
| Q8 | **4 mobili in ottima copertura che poi si muovono** (B si allontana, C si avvicina) durante 38 KB | gradino scelto sul peggiore all'inizio; B esce se perde il collegamento; nessuna interruzione della voce | il caso descritto dall'autore |
| Q9 | **5-8 ricevitori** (con N come partecipante), poi **9 o più** | fino a 8 slot ordinati; oltre 8 il modello non è simulato: osservare cosa succede | N conta come un partecipante |
| Q10 | **Ritentativo dell'operatore** a migliore e peggiore delle rimaste | punto-punto, a conferma sul telefono, **mai** un secondo CQ | prova che il CQ non si ripete da solo |
| Q11 | **Voce in corso** quando A manda l'avviso, e voce che comincia durante la sessione | l'avviso aspetta la fine dell'over; pause di 5 s ogni 20 s di dati; voce mai interrotta | arbitro |
| Q12 | **N occupato** con un'altra sessione | il CQ non lo coinvolge; B, C, D lo ricevono comunque | N non è necessario alla consegna |
| Q13 | **SD di N piena, assente o con area OTA incompleta** | il CQ funziona identico (nessuna dipendenza dalla SD) | conseguenza del principio |
| Q14 | **Due nominativi con slot che collidono** | l'OFFER con l'elenco evita la collisione dal secondo giro | già coperto sul PC |
| Q15 | **Mobile in Voce V2 / Voce V3** fra i ricevitori | chiarire cosa fa: il riavvio fra i modi non cambia da solo; con SÌ passa ai dati? | **da verificare**, non decisa |
| Q16 | **Oggetto più grande** (38 KB) a segnale debole (attenuatori -125 dBm equivalenti) | gruppo più rapido di 3 invii di fila (modello: 2 min contro 4 a -125 dBm con 4 ricevitori) | confronto col simulatore |

## Criteri di superamento (di partenza)
- **Nessun CQ lascia file sulla SD di N** e nessuna quota resta riservata dopo la fine.
- **Canale libero** entro 2 secondi dall'ultimo STATUS (salvo voce).
- **Nessuna ritrasmissione non richiesta** dopo la consegna a tutti i partecipanti.
- Una mobile che si indebolisce **non rallenta** le altre oltre le 3 finestre di attesa.
- Voce mai interrotta; tutte le trasmissioni nei propri slot.

## Decisioni dell'autore del 06/12/2026 (domande a scelta multipla)
1. **Aiuto del nodo: ripete i mancanti.** Il nodo è partecipante con il suo slot e, avendo sentito il mittente dall'alto, **ritrasmette nello slot dei mancanti solo i pezzi che le mobili deboli o nascoste non hanno**. Non conserva nulla sulla SD. (Realizzato sul PC: solo l'apertura della finestra e l'assenza di quota; **la ritrasmissione dei mancanti non è ancora scritta**.)
2. **Quando smette: appena tutti hanno tutto.** Quando tutti i partecipanti dell'OFFER hanno completato o sono usciti (3 finestre di silenzio); canale libero subito dopo l'ultimo STATUS.
3. **Chi arriva dopo: ignorato.** Il gruppo è quello dell'OFFER; niente ripetizione in differita. Per recuperare serve il ritentativo dell'operatore (punto-punto, Q10).
4. **Gradino: solo scendere.** Si sceglie all'inizio sul peggiore e si può solo abbassare se un partecipante peggiora.

Effetti sui casi: Q6 e Q7 provano la ritrasmissione dei mancanti da parte di N; Q5 e Q9 devono mostrare che chi arriva dopo non rientra; Q4 e Q8 che il gradino non sale mai.

## Risultati del simulatore (`tools/sim_cq_nodo.py`, 06/12/2026; modello astratto, nessuna misura su schede)
200 prove per caso, oggetto 5000 B, livelli fissi più rumore e deriva; ogni riga è **senza nodo / con nodo alleato / via nodo (CQ dal nodo)**.
| Caso | Servite | Mediana |
|---|---|---|
| 1) 4 mobili forti | 4/4 · 4/4 · 4/4 | 50 s · 58 s · 72 s |
| 2) 3 forti e 1 debole dal mittente | 4/4 · 4/4 · 4/4 | 79 s · 63 s · 72 s |
| 3) 3 forti e 1 nascosta | **3/4** · 4/4 · 4/4 | 45 s · 71 s · 72 s |
| 4) una mobile si allontana (-12 dB/min) | 3/4 · 4/4 · 4/4 | 56 s · 62 s · 72 s |
| 4b) una mobile esce di copertura | 3/4 · 3/4 · 3/4 | 56 s · 70 s · 78 s |
| 5) 8 mobili (2 deboli, 1 nascosta) | 7/8 · 8/8 · 8/8 | 2 min · 2 min · 2 min |
| 6) mittente in posizione scarsa (-131 dBm) | 4/4 · 4/4 · 4/4 | **13 min** · 69 s · **72 s** |
La regola **realizzata nel firmware** (`CqAlly`: pezzi che mancano ancora dopo la finestra del mittente, e tutti quelli di chi non sente il mittente: il nodo non conosce i livelli) è provata nel simulatore (`rule="persistenti"`): serve la nascosta sempre, non trasmette nulla con mobili forti e, con una mobile debole, mediana 66 s contro 63 s della regola ideale sui livelli.
Letture: il nodo che ripete i mancanti **serve la nascosta e la debole**, costa pochi secondi con mobili tutte forti (il nodo trasmette quasi nulla), non ritrasmette dopo l'ultimo STATUS e non rallenta l'uscita di chi esce di copertura; il **via nodo** vince quando il **mittente è in posizione scarsa** (un tratto veloce dal mittente al nodo, poi il nodo parla a tutte con il suo livello). **Limiti:** livelli fissi, perdita per frame da una tabella semplice, nessun terminale nascosto fra le mobili, incontro a slot con costo fisso, N conta come un partecipante e si assume che sia sempre libero.

## Invio via nodo dall'app (06/12/2026)
Il campo **VIA** dell'app (e dell'APK) manda l'oggetto al nodo, per esempio `IU5HJU/N`; il destinatario scelto (`CQ` o un nominativo) viaggia nell'OFFER come destinatario finale. Il nodo memorizza e ritrasmette con le regole decise: a un **nominativo** con ritentativi a scalare, avviso e conferma (Road12); a **CQ** una sola volta, poi cancella (nessuna ripetizione in differita). Casi di prova su schede da aggiungere: **Q17** mobile con VIA = nodo di casa e destinatario CQ (A resta libero appena il nodo ha tutto); **Q18** lo stesso con destinatario nominato fuori portata del nodo; **Q19** VIA con un nominativo che non è un nodo (nessuno risponde: l'invio fallisce senza bloccare il canale); **Q20** VIA in modo Voce (la richiesta in voce è per il nodo).

## Superato: domande aperte prima delle decisioni (per memoria)
1. **Come N aiuta nel CQ:** (a) solo **ascolta e conta come partecipante** (non ritrasmette); (b) **ripete nello slot dei mancanti** i pezzi che le mobili deboli non hanno (ponte per i terminali nascosti), senza conservare; (c) **ripete tutto in parallelo** (come un ripetitore del GRUPPO, ISO) per estendere la copertura.
2. **Quando N smette:** appena tutti i partecipanti dichiarati hanno tutto, o allo scadere di una finestra.
3. **Chi entra dopo l'inizio** (mobile in movimento): ignorata, oppure ammessa se N la sente e ha ancora pezzi da dare.
4. **Gradino:** restare quello del peggiore all'inizio, o ricalcolare con i report di N durante la sessione.
