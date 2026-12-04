# Prove sul campo: dove LoRa e FSK si sovrappongono (04/12/2026)

**Scopo (autore):** capire a che distanza e con che livello conviene l'FSK, quando serve il LoRa e dove le prestazioni si sovrappongono. **Strumento:** il comando seriale **`GRADINO`**, che **blocca la scheda che invia a un solo gradino** (R0-R2 FSK, R3-R14 LoRa) e toglie la negoziazione automatica. **Stato: provato sul PC (`tests/test_send_phase.cpp`: gradini 0, 2, 4, 6, 10 restano bloccati per tutto l'invio); mai provato su schede.**

## Il comando
- `GRADINO <0-14>` o `GRADINO R4`: blocca. Gli invii **di questa scheda** (quella che invia) fanno HELLO come sempre, passano al gradino indicato con il solito scambio MODE-SET/MODE-ACK, **non fanno prova di scelta** (la prova c'è e si vede nell'elenco dei passi, ma il risultato non cambia il gradino) e durante il trasferimento **non salgono e non scendono**. Se il collegamento si perde si riprova finché non scade il tempo senza progressi (come per ogni invio).
- `GRADINO AUTO`: negoziazione normale. `GRADINO` da solo mostra lo stato. `STATO` lo ripete. **Non si salva:** dopo un riavvio la scheda torna libera.
- **Gradino che i due chip non hanno in comune** (per esempio R3 sull'SX1278, o R0 sull'SX1262, R12-R14 senza TCXO): avviso `[invio] gradino bloccato Rn non in comune con l'altra scheda: negoziazione normale`, e l'invio va avanti libero.
- L'OLED e l'elenco nell'app mostrano `Passo a Rn ... gradino bloccato`; il registro (`LOG`) e la seriale hanno le righe `[invio]` e `[gradino]`.
- Il gradino bloccato vale solo per chi **invia**. L'altra scheda segue i comandi del mittente come sempre.

## Procedura suggerita
1. Due schede con le stesse impostazioni (frequenza, potenza `POWER`, antenne); **segnare la distanza e il livello** (il livello lo scrive la misura iniziale: `Misuro il livello ... dBm`).
2. Per ogni gradino da confrontare (per esempio R0, R1, R2, R4, R5, R6): `GRADINO Rn` sulla scheda che invia, **5 invii** dello stesso file (stessa immagine, stesso numero di byte), annotare `fine invio ... N s`, esito (`100% confermato`?) e le prove.
3. Ripetere a distanze crescenti (o con attenuatori fissi: 10, 20, 30 dB). Dove l'FSK non conclude più (`motivo 4/5`, tempo massimo o nessun progresso) e il LoRa sì, c'è il punto di sovrapposizione.
4. `GRADINO AUTO` alla fine, per confrontare con la negoziazione normale.

## Avvertenze
- Con il gradino bloccato un invio può **non finire mai** (FSK fuori portata): la scheda smette dopo il tempo senza progressi (`giveUp`, almeno 900 s) o quando si preme **Annulla** sul telefono. Per prove corte, usare file piccoli.
- R0 oggi (04/12/2026) non regge ai livelli forti (4-7 PROBE su 8): si veda `docs/negoziazione-fsk.md` per i rimedi provati (preambolo, AGC/AFC, OLED) e quelli in corso.


## Banco di prova della radio, senza protocollo (FSKRX / FSKTX / FSKTUNE)
**Dove si trova:** sono **comandi seriali** del firmware V3 mobile (si scrivono nel monitor seriale, come `STATO`) e, **automatizzati, nella scheda «Banco radio V3» dell'applicazione PC** (`python3 app`, vedi [applicazione.md](applicazione.md)): sweep di gradini, pause e impostazioni radio, con un solo registro e un CSV.

Serve a misurare **quanti frame arrivano** a un gradino, indipendentemente dal protocollo delle immagini.
1. Scheda **ricevente**: `FSKRX <gradino> <secondi>` (per esempio `FSKRX 0 30`). Ascolta per quel tempo.
2. Scheda **trasmittente**, subito dopo: `FSKTX <gradino> <quanti> <pausa ms>` (per esempio `FSKTX 0 200 0`). Manda `quanti` frame numerati da 32 byte (con CRC16 e byte pseudocasuali).
3. La ricevente stampa `[banco] R0: ricevuti N interi su 200 attesi (x%), corrotti C, doppi D` e l'elenco dei numeri persi: si vede **se si perdono a gruppi, il primo, uno ogni N**.
4. Per cambiare le impostazioni radio al volo sulle due schede: `FSKTUNE <filtro kHz|0> <gaussiano 0|3|5|10> <preambolo bit|0>` (filtro di ricezione 0 = automatico; gaussiano 0 = nessuno; preambolo 0 = di base 48 bit) e `FSKAGC <trigger> <afc>`. `FSKTUNE 0 0 0` ripristina.
5. Dopo ogni prova la radio torna al gradino della Station. Durante la prova la scheda non fa altro (fino a 120 s per FSKRX).
Prove consigliate a R0 e R1 (e R4 di confronto): 200 frame con pausa 0, poi 5, poi 20 ms; poi con `FSKTUNE 200 0 0` e `FSKTUNE 250 0 0` (filtro più largo), `FSKTUNE 0 5 0` (gaussiano BT 0,5 su entrambe) e `FSKTUNE 0 0 96` (preambolo da 12 byte).

## Prova reale IU5HJU (SX1278) – IK5PWR (SX1262), 15,1 km (04/12/2026)

- Distanza dall'OLED 15,1 km. Perdita di spazio libero a 433 MHz circa 109 dB; misurata circa 146 dB (livello −129 dBm con 17 dBm, −126 con BOOST +20): circa 37 dB di perdita in più (ostacoli, antenne, diffrazione).
- Con IU5HJU a 2 dBm (valore salvato) il livello sarebbe circa −144 dBm, sotto la sensibilità di R10: HELLO senza risposta. A 17 dBm il collegamento si apre.
- **Provato su schede vere:** T-Beam SX1262 avviato e funzionante in modo Dati; invii completi a R9, R10, R11 su LoRa (1730-1943 byte in 125-300 s; 24-49 byte in 42-71 s). **Non provato:** FSK (R0-R2, impossibile a questo livello), voce, G.711.
- Aperto: a −126 dBm le PROBE danno 1-4/8 a R9/R10 contro un margine atteso di 6-10 dB; la soglia 8/8 fa rimbalzare la negoziazione (un invio da 158 s finito a zero byte). Il firmware di IU5HJU era più vecchio (senza `GRADINO`/`FSKRX`).
- Il registro ora stampa `[ricevuto] da ..., distanza, RSSI, SNR` a fine ricezione (prima la distanza era solo sull'OLED).

### Soglia delle PROBE (decisione del 04/12/2026)

Motivo: la sonda chiedeva 8/8 (perdita 0%) mentre il trasferimento tollera una perdita del 20% con ritrasmissione selettiva; con probabilità di ricezione p per frame, 8/8 capita con p^8 (p=0,9 → 43%, p=0,8 → 17%). A 15 km i valori sullo stesso livello (−126 dBm) andavano da 0/8 a 8/8, e ogni gradino scartato costava un MODE_SET sul gradino che perde e, se fallisce, una risincronizzazione da circa 30 s.
Scelta dell'autore: **6/8 (`kProbeOk` 0,75) e discesa in trasferimento a 25% (`kLossDown` 0,25)**, coerenti fra loro. Nel simulatore (134 scenari) nessun esito cambia, 12 tempi migliorano (a −128 dBm da 553 s a 216 s e da 802 s a 619 s), 3 peggiorano (per esempio −118 dBm «oscilla»: 359 s → 390 s). **Non provato su schede vere**: il simulatore ha canali costanti o a gradino, non l'evanescenza di un percorso reale. Da verificare sul collegamento a 15 km confrontando i tempi con quelli del 04/12 (R10: 125-300 s per 1730-1943 byte).
