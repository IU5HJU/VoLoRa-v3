# La voce V2 nel firmware V3: abbandonata (08/12/2026)

**La voce V2 non è nel firmware V3** (mobile e nodo). Decisione dell'autore dell'08/12/2026: per snellire il firmware e liberare RAM. La voce di oggi è in [voce-standard-v3.md](voce-standard-v3.md): **voce standard** (Codec2 3200 bloccato), **voce diretta** (Codec2 da 3200 a 700C) e **Dati**, con il ripetitore del nodo. La v2 resta repository, esperienza e infrastruttura (reflector) che non si modifica; il reflector traduce la voce fra v2 e V3 ([reflector-v3.md](reflector-v3.md)).

## Perché: la RAM (misure del 03-04/12/2026 sulla T3, che non ha PSRAM)
- **La voce V2 chiede circa 167-168 kB di heap:** Codec2 41 kB, audio I2S con i buffer DMA 75 kB, `VoiceNode` 50 kB (dentro ci sono 29 kB di `RxStream`).
- **La T3 ne aveva circa 143 kB** all'ingresso della voce (165 kB dopo la Station, 144 kB dopo il Bluetooth): mancavano circa 25 kB, e per ricevere le immagini ne servivano altri (buffer di ricezione da 34 kB e mittente da 12 kB). Voce V2 e immagini **non stavano insieme**: da qui i due modi con riavvio.
- **Prime prove:** la voce non partiva (`i2s_alloc_dma_buffer … Error malloc dma buffer`) e il Bluetooth, inizializzato dopo, non trovava memoria (`phy_init: failed to allocate memory for RF calibration data`, `abort()`, riavvii continui).
- **Dopo molte correzioni** (Station da 5,6 kB invece di 27, voce avviata dopo il Bluetooth, blocchi grandi riservati per primi, slot del ponte ridotti, NimBLE alleggerito, stack del loopTask a 20 kB per la codifica Codec2 che usa più di 16 kB al PTT) la voce partiva e il PTT funzionava, ma **l'heap libero a voce pronta era di 19-25 kB** e un blocco da circa 17 kB non era utilizzabile: ogni allocazione grande poteva fallire (per esempio il comando `LOG`, `ALLOCAZIONE FALLITA: 3080 byte`). Il margine restava di pochi kB anche sulla T-Beam (crash osservati).
- **Il nodo** non ha bisogno di Codec2 né dell'audio: la sua stazione di ripetizione occupa meno di 4,5 kB ([voce-standard-v3.md](voce-standard-v3.md)).

Il resto della storia (architettura, prove P19-P30, arbitro della radio, Diretta standard della v2) non c'è più: la voce V2 non esiste nel firmware V3, e le prove della voce di oggi sono in [piano-prove-schede-v3.md](piano-prove-schede-v3.md).
