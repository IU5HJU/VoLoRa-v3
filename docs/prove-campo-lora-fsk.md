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
