# Ricevitore SDR in tempo reale per il V3 (12/12/2026)

`tools/sdr/ricevitore-live.sh` (icona «Ricevitore SDR in tempo reale» sul portatile dell'autore). Con una chiavetta RTL-SDR/NESDR ascolta le schede senza una scheda ricevente. Installazione di GNU Radio e gr-lora_sdr: `docs/sdr.md` del repository v2. Il demodulatore è quello del v2 (`lora_rx.py`), **non modificato**, con i parametri V3: sync word **0x5D**, preambolo **8** simboli, CR 4/5.

| Voce del menu | Gradino | Audio |
|---|---|---|
| Voce standard | R5, LoRa 250/SF7 | Codec2 3200 |
| Voce diretta 1200 | R7, LoRa 250/SF9 | Codec2 1200 |
| Voce diretta 700C | R8, LoRa 125/SF9 | Codec2 700C |
| Gradino di incontro | R10, LoRa 125/SF12 | nessuno: descrizione dei frame |
| Altro gradino LoRa | R4-R10 | nessuno |
| V2 | il ricevitore di prima | come prima |

`tools/sdr/v3_decode.py` descrive ogni frame V3 (beacon, testi, chiamate, mesh...) e suona la voce in ordine: scarta le copie del ripetitore, rifà con la parità XOR un pacchetto perso per gruppo di 4 (voce standard). Si ascolta **un gradino alla volta**.

**Limiti:** i gradini FSK (R0-R2: dati, immagini, G.711) non si ricevono; R3 (SF6) escluso.

**Provato sul PC:** decodificatore con frame del riferimento Python (`tests/app/test_v3_decode.py`); trasmettitore software di gr-lora_sdr → demodulatore con sync 0x5D e preambolo 8 a SF7/250, SF9/125 e SF12/125 (frame di prova di testo, non voce). **In aria (12/12/2026):** il demodulatore parte con la chiavetta NESDR SMArt v5; l'autore ha poi provato il ricevitore con le schede e riferisce che «funziona» (**dichiarazione sua, senza log: non si sa quale voce del menu né con quale qualità**). **NON provato o non noto:** le altre voci del menu in aria, il recupero con la parità e le copie del ripetitore con segnali veri.
