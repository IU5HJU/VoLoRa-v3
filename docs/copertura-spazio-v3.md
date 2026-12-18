# Spazio dello storico delle coperture e rotazione di 6 mesi (STUDIO, 18/12/2026)

**Stato:** **rotazione di 6 mesi con riassunto mensile decisa dall'autore il 18/12/2026**; nessuna copia di sicurezza su altro disco (deciso). Studio su richiesta dell'autore (IU5HJU). **Tutti i numeri sono stime**: la dimensione di una riga è misurata su dati **inventati** con la forma vera; i punti al giorno vengono da **ipotesi dichiarate** sotto. Nessuna misura da schede o dal reflector. Il calcolo si rilancia con `python3 tools/stima_spazio_coperture.py`.

Contesto: lo storico sta sul disco USB di Prime (`docs/copertura-nodi-v3.md` §5). L'autore propone una **rotazione di 6 mesi** per non affollare il disco.

## 1. Quanto pesa un punto
Un punto = una riga JSON: ora, nodo, mobile, latitudine, longitudine, gradino, RSSI, SNR.
- **Riga grezza:** circa **102 byte** (misurata su 200 000 righe inventate della stessa forma).
- **Riga compressa (gzip -9):** circa **15 byte** (rapporto 6,6 a 1 su quei dati).
- **Cautela:** nei dati veri il rapporto può cambiare. Per prudenza, ragionando sul peggio, si può contare 4 a 1 (circa 25 byte per riga): i totali compressi qui sotto crescerebbero di circa il 60%.

## 2. Ipotesi sui punti al giorno (per nodo)
- **Fermo:** 1 BEACON ogni 10 minuti = 6 all'ora. **In movimento:** al massimo 1 al minuto = 60 all'ora (limite alto, `docs/posizione-r10-v3.md`).
- Si contano **tutti** i BEACON mandati, come se il nodo li sentisse tutti: è un **massimo**. In pratica il nodo ne sente solo una parte.
- Ai BEACON si aggiungono i punti R5 (uno per ogni PTT, ipotesi: 50, 200, 500, 1000 al giorno).

| Scenario (per nodo) | mobili sentite | ore attive al giorno | in movimento | punti/giorno |
|---|---|---|---|---|
| piccolo | 5 | 8 | 20% | 722 |
| medio | 20 | 8 | 20% | 2888 |
| grande | 50 | 12 | 30% | 13 820 |
| limite | 50 | 24 | 100% | 73 000 |

## 3. Dimensione dei file
Per nodo (1 mese = 30 giorni, 6 mesi = 183 giorni):

| Scenario | MB al mese (grezzo) | MB al mese (gz) | 6 mesi (gz) |
|---|---|---|---|
| piccolo | 2,2 | 0,3 | 2 |
| medio | 8,8 | 1,3 | 8 |
| grande | 42,3 | 6,4 | 39 |
| limite | 223,4 | 33,6 | 205 |

## 4. Disco occupato con la rotazione di 6 mesi
A regime: **5 mesi chiusi compressi + 1 mese in corso non compresso** (al massimo).

| Scenario | 1 nodo | 10 nodi | 50 nodi |
|---|---|---|---|
| piccolo | 4 MB | 39 MB | 194 MB |
| medio | 15 MB | 155 MB | 774 MB |
| grande | 74 MB | 741 MB | 3,7 GB |
| limite | 392 MB | 3,9 GB | 19,6 GB |

**Lettura:** con pochi nodi e uso normale (piccolo e medio) lo storico sta sotto 1 GB anche con 50 nodi. Solo lo scenario «limite» (che non è realistico: tutte le mobili in movimento 24 ore su 24) arriva a gigabyte. Un disco USB di qualunque taglia lo regge.

Mappa corrente (`correnti/`): 36 settori per 3 layer, circa **2 kB per nodo**: trascurabile.

## 5. La rotazione
**Regola decisa (18/12/2026):** a ogni cambio di mese il reflector **cancella i file più vecchi di 6 mesi**. Restano al massimo 6 mesi chiusi più quello in corso.

- **Perdita:** dopo 6 mesi il punto singolo non c'è più. Con la rotazione, il periodo selezionabile nella mappa arriva fino a 6 mesi fa.
- **Riassunto mensile (deciso):** prima di cancellare un mese si salva un **riassunto** per nodo e layer: i 36 raggi dei settori, il numero di punti e le date (circa 1 kB). Dodici mesi sono circa 12 kB per nodo: la **forma della copertura** di ogni mese resta per sempre, anche se i punti no. Così la storia lunga («com'era la copertura due anni fa») non si perde e il disco non cresce.
- **Nessuna copia di sicurezza** (deciso 18/12/2026): dopo 6 mesi i punti singoli si perdono; resta il riassunto. Un guasto del disco USB fa perdere anche lo storico dei mesi in corso: è accettato.
- **Sicurezza della cancellazione:** il reflector cancella **solo** i file con il nome `AAAA-MM.jsonl[.gz]` sotto la cartella dello storico, mai altro; e solo dopo aver scritto il riassunto del mese.

## 6. Che cosa non so
- Quanti nodi, quante mobili e quanti BEACON arriveranno davvero: le ipotesi sono inventate, non misurate.
- Il rapporto di compressione sui dati veri.
- Quanto spazio c'è libero sul disco di Prime: **da dire all'autore**; se è grande, la rotazione si può allungare a 12 mesi senza problemi.

## 7. Decisioni
**Prese dall'autore (18/12/2026):**
1. Rotazione di **6 mesi**.
2. **Riassunto mensile** salvato prima di cancellare.
3. **Nessuna copia di sicurezza** su un altro disco: i file vecchi si cancellano e basta (resta il riassunto).

## 8. Disco meccanico: scritture raggruppate (decisione dell'autore, 18/12/2026)
Il disco USB di Prime è **meccanico**: va gestito con attenzione e **non tenuto in rotazione inutilmente**. Il reflector delle coperture è fatto di conseguenza (`tools/coverage_store.h`, `reflector/copertura.patch`):
- **I punti si raccolgono in memoria** e si scrivono **tutti insieme una volta ogni ora** (opzione `--coverage-flush-min`, di base 60), a fine programma, o se si accumulano 2000 righe (circa 200 kB). Con 20 mobili che mandano un BEACON ogni 10 minuti sarebbe stata una scrittura ogni mezzo minuto: il disco non sarebbe mai andato a riposo.
- **La mappa corrente e gli elenchi dei mesi stanno in memoria**: aprire la mappa, o il menu Coperture ogni minuto, **non tocca il disco**. Il disco lavora solo se si chiede un mese passato o lo scarico di un file.
- **La rotazione di 6 mesi si fa all'avvio e una volta sola al cambio di mese**, non ogni ora (ogni ora si guarda solo la data, in memoria).
- **Costo dichiarato:** se il reflector muore di colpo (luce, blocco) si perdono al massimo i punti dell'**ultima ora**. La mappa corrente si ricostruisce da quelli già scritti. Con un arresto normale (`systemctl stop`) tutto si scrive.
- Il mese in corso e la mappa corrente mostrano anche le righe ancora in memoria; il file del mese per lo scarico no (arriva col prossimo flush).
**Fuori dal reflector (da vedere su Prime, non toccato):** se il disco ha un timer di riposo (`hdparm -S`), come è montato (`noatime` evita scritture per i soli accessi) e se il backup notturno lo sveglia già: sono impostazioni di Prime, da guardare insieme.
**Non provato su Prime né con il disco vero.**

## 9. Dove sta l'archivio su Prime e il tetto di spazio (decisione dell'autore, 18/12/2026)
**Quadro letto da Prime (output dell'autore):** il disco USB meccanico **non resta montato**: lo script `/usr/local/bin/praim-backup.sh` lo monta su `/mnt/backup`, scrive il backup, lo smonta e lo ferma (`sdparm --command=stop`). Il disco di sistema `/` è da 1,9 GB, **91% pieno, 179 MB liberi**. Il servizio `vlreflector` gira come utente `vlreflector` con `StateDirectory=vlreflector` e `ProtectSystem=strict` (scrive solo in `/var/lib/vlreflector`). `/var/lib/vlreflector` è nell'elenco del backup notturno.
**Decisione (soluzione 1):** l'archivio sta nel disco di sistema, in **`/var/lib/vlreflector/coperture`** (scrivibile dal servizio, dentro il backup notturno, il disco USB non si sveglia mai per lui). **Mai sotto `/mnt/backup`**: con il disco smontato la cartella si creerebbe sul disco di sistema e lo riempirebbe.
**Tetto di spazio** (`--coverage-max-mb`, di base **40 MB**): oltre il tetto i nuovi punti entrano nella mappa corrente (memoria) ma **non nello storico su disco**; si contano (`scartati`), il log scrive ogni ora «tetto raggiunto» e la mappa lo dice («Storico pieno»). La rotazione mensile cancella i mesi oltre i 6 e libera spazio: lo storico riprende da solo. Lo spazio usato si ricalcola dai file all'avvio.
**Da guardare dopo qualche settimana:** lo spazio reale usato (`du -sh /var/lib/vlreflector/coperture`) e quello libero di `/`. Se il disco di sistema si stringe troppo: abbassare il tetto o passare alla soluzione 2 (mesi vecchi sul disco USB durante il backup notturno).
**Non provato su Prime.**
