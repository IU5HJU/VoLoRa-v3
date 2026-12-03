# Snellimento del firmware mobile (03/12/2026): cosa è stato tolto e cosa resta da decidere

**Motivo:** nella prima prova del firmware con la voce la T3 ha esaurito la RAM (memoria libera 19 KB dopo l'avvio della voce, Bluetooth che non parte, riavvio continuo: [voce-v2-nel-v3.md](voce-v2-nel-v3.md) §6b-6c). Le **funzioni devono essere le stesse su tutto l'hardware** (T3, T-Beam SX1262 e SX1278, Heltec): niente varianti per scheda. La voce parte solo dove c'è l'audio della v2 (la Heltec non ce l'ha: resta spenta da sola).

## Decisioni dell'autore
1. **Tolti il Wi-Fi della scheda e tutta la pagina per iPhone** (punto di accesso, server web, WebSocket, DNS, pagina nel firmware, comando `WIFI`, voce di menu «Wi-Fi»). **L'iPhone non è più supportato**: si usa Android con l'app VoLoRa-V3 (Bluetooth). Il **registro della scheda** che prima si leggeva dal Wi-Fi arriva ora al telefono via Bluetooth (`C_LOG`/`E_LOG`, pulsante «Registro della scheda» nella pagina).
2. **Tolti i comandi SYSOP dal firmware; sezione Sysop nell'app.** Il telefono **genera la chiave a 32 caratteri esadecimali** (16 byte), **firma i comandi** V2 (modo 5, codici 1-7: STATO, SPEGNI, SPEGNI A TEMPO, RIACCENDI, RIAVVIA, IDENTIFICA, POTENZA) con HMAC-SHA256 e **verifica le risposte** dei ripetitori. La scheda **non ha più nessuna chiave né firma**: trasmette il pacchetto V2 già firmato (`C_SYSOP_TX`) e rimanda al telefono le risposte del modo 5 (`E_SYSOP_RX`). Solo i codici V2 (scelta dell'autore); i comandi V3 (stato esteso, frequenza e gradino, testi) **non ci sono**. Tolti anche il nucleo `sysop.h`, il nodo Python `sysop_node.py` e i loro vettori.
3. **Tolti i testi predeterminati dal firmware; stanno nell'app.** Cinque testi nel telefono (localStorage dell'app); `C_TEXT_SEND [lunghezza, testo]` fa mandare alla scheda il testo (frame TESTO con la sua posizione, due copie). **Conseguenza:** il dispositivo **non manda più testi da solo, senza telefono** (la seriale ha `SENDTEXT <testo>` per le prove).

## Misure (RAM statica, righe «RAM:» della CI, stessa T3 con voce)
| | RAM statica | Flash |
|---|---|---|
| Prima (con Wi-Fi e pagina per iPhone) | 124 368 byte | 1 568 501 byte |
| Senza Wi-Fi (misura del 03/12/2026) | 98 908 byte | 1 073 709 byte |
| **Differenza** | **circa 25 KB** | **circa 480 KB** |
La Station occupa **5,6 KB** invece di 27 (motore del ping-pong e mittente sullo heap a richiesta). La RAM statica **dopo** le ultime rimozioni sarà nella CI (testi e Sysop non erano in RAM: il guadagno è soprattutto flash).

## Aggiornamento 04/12/2026: misure sulla T3 e due modi
Heap libero in avvio: 165 KB dopo la Station, 144 KB dopo il Bluetooth; la voce costa **Codec2 41 KB + audio 75 KB + VoiceNode 50 KB = circa 167 KB**. Non entra insieme alle immagini. **Applicato:** buffer di ricezione (34 KB) sullo **heap, solo in modo Dati**; coda del Bluetooth da 48 a 24 messaggi (6 KB); **due modi Voce/Dati con riavvio** ([voce-v2-nel-v3.md](voce-v2-nel-v3.md) §6e).

## Da decidere con i numeri della prima prova
Interventi **non ancora applicati** (l'autore non ha ancora scelto): buffer di ricezione da 32 KB sullo heap a richiesta (`rxBuf`), coda del Bluetooth da 48 a 16 messaggi (circa 8 KB), NimBLE al minimo (una connessione, niente ruolo centrale e osservatore), registro da 6 a 3 KB, meno slot nel ponte. La voce parte solo con almeno 100 KB di heap libero (stima): la prova su scheda dice quanto manca davvero (`[avvio] heap libero …` e `[voce] heap libero …` sulla seriale).
