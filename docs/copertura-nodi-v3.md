# Copertura dei nodi dai segnali di posizione e dalla qualità (STUDIO, 17/12/2026)

**Stato:** studio aperto su richiesta dell'autore (IU5HJU). **Nessun codice per questa parte, niente provato su schede.** Il disegno si vede nel mockup `docs/mockup-copertura-v3.html` (**dati di esempio inventati**, non misure).

## 1. L'idea
Ogni volta che un nodo sente una mobile, conosce **dove** era (la posizione nel frame) e **come** l'ha sentita (RSSI e SNR). Mettendo insieme i punti si disegna la copertura vera del nodo, senza uscire a misurare. Tre strati, ognuno di un colore:
1. **R10 misurato** (azzurro): dove il nodo ha sentito la mobile a R10.
2. **R5 misurato** (arancio): dove il nodo ha sentito la voce a R5.
3. **Virtuale** (viola): la copertura **calcolata** dalla differenza di sensibilità teorica fra R5 e R10. È una previsione.

## 2. Da dove vengono i dati
| Strato | Posizione | Qualità | Stato |
|---|---|---|---|
| R10 | BEACON di posizione automatico della mobile (15 byte, `docs/posizione-r10-v3.md`) | RSSI e SNR misurati dal nodo | **la mobile lo manda** (scritto il 17/12/2026, solo modo Dati, mai su schede); **il nodo non lo raccoglie ancora** |
| R5 | pacchetto 0 (START) di ogni PTT: porta la posizione (`docs/voce-standard-v3.md`) | rapporto di ricezione del nodo (RSSI, SNR; v2 `quality_report.h`, `kNodeQuality`) | il reflector oggi registra le posizioni (tracce) ma **non** RSSI/SNR per punto |
| Virtuale | calcolato | nessuna | da scrivere |

## 3. Il calcolo dello strato virtuale
- Sensibilità teoriche: **R5 = −121,5 dBm**, **R10 = −137 dBm** (`docs/scala-modi.md`, `docs/hello-r10-nodo-v3.md`). Differenza **ΔS = 15,5 dB**.
- Con un esponente di perdita *n* (2 = spazio libero), a parità di potenza la portata cresce di **k = 10^(ΔS / (10·n))**:

| n | 2,0 | 2,5 | 2,7 | 3,0 | 3,5 | 4,0 |
|---|---|---|---|---|---|---|
| k | 5,96 | 4,17 | 3,75 | 3,29 | 2,77 | 2,44 |

- **Strato virtuale = bordo della copertura R5 misurata, portato fuori di k in ogni direzione.** Se R10 si comportasse come dice la teoria, arriverebbe fin lì.
- **n non si sa a priori:** si ricava dai punti misurati (regressione dell'RSSI contro il logaritmo della distanza dal nodo, per nodo). Finché i punti sono pochi si usa un valore di partenza dichiarato.
- Il confronto con lo strato R10 misurato dice cose utili:
  - **viola oltre l'azzurro** = R10 dovrebbe arrivare ma nessuna mobile c'è mai stata: **zona da esplorare**;
  - **azzurro oltre il viola** = collegamento migliore del modello (antenna alta, linea di vista);
  - **coincidono** = il modello descrive bene il nodo.
- Il calcolo inverso (da R10 misurato a R5 previsto) si fa con lo stesso fattore al contrario.

## 4. Come si disegna
- Un punto = posizione + gradino + RSSI + SNR + ora + nominativo. Colore dello strato dal gradino; tonalità dal **margine** sul limite di quel gradino (RSSI meno sensibilità).
- Il bordo di ogni strato = contorno delle zone con punti (per esempio per settori angolari dal nodo, **il punto più lontano di ogni settore**), non un cerchio.
- Filtri: nodo, finestra di tempo (24 ore, 7 e 30 giorni), nominativo. Una mobile ferma con tanti punti non pesa più di una in movimento (un punto per cella).
- Nessun dato di un nominativo si nasconde: nominativo e posizione sono sempre mostrati (`docs/regole-radioamatoriali.md`).

## 5. Che cosa serve per farlo davvero (nessuno è fatto)
1. **Il nodo raccoglie** il BEACON di posizione a R10 con RSSI e SNR (oggi non lo decodifica).
2. **Il nodo li manda al reflector** in un messaggio nuovo (oggi i messaggi del nodo non portano posizione di una mobile con qualità).
3. **Il reflector li registra** per nodo, gradino, RSSI e SNR e li serve alla mappa (patch in `reflector/`, la v2 non si tocca).
4. **La mappa** (`site/mappa-tracce.js`, `site/mappa-app.js`) disegna i tre strati.

## 6. Limiti dichiarati
- **Il nodo non sente la mobile in qualunque momento:** a riposo ascolta R10, in voce ascolta R5. I punti arrivano quando il nodo è nello stato giusto: la copertura a R5 si riempie solo con le conversazioni vere.
- **Un punto non sentito non si vede:** la mappa mostra dove si è sentiti, non dove non si è sentiti.
- **La previsione vale quanto *n*:** con pochi punti è una stima, e va scritto sulla mappa.
- **La potenza della mobile** deve essere nota o uguale (+17 dBm di base; il +20 del beacon cambierebbe il margine: il frame non la porta, va deciso).
- Tutto è non provato su schede.

## 7. Decisioni aperte (all'autore)
1. **Dove si vede:** nella mappa pubblica del reflector, nella pagina del nodo, nell'app, o in più posti?
2. **Visibile a tutti** o solo a chi gestisce il nodo? (La posizione di una mobile è già pubblica sulla mappa delle tracce.)
3. **Finestra di tempo di partenza** (proposta: 7 giorni) e **quanti punti tenere** per nodo.
4. **Valore di partenza di *n*** finché i punti sono pochi (proposta: 3,0).
5. **La potenza** va nel frame del BEACON di posizione (1 byte) o si dà per nota?
6. **Il nodo manda un BEACON «sono a R10»** ogni tanto? Oggi una mobile in Dati non sa che il nodo esiste, quindi la regola «posizione solo se si è sentito un nodo negli ultimi 15 minuti» rischia di non farla partire mai (§ `docs/posizione-r10-v3.md`).
