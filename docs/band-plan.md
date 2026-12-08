# Il band plan ARI e il progetto (70 cm, 13 cm, 23 cm)

> **Nota del 08/12/2026 — la voce V2 è abbandonata nel firmware V3.** 433,475 MHz resta la frequenza di partenza e il canale di incontro, ma non ospita più la voce V2: ci stanno la voce standard V3 e i dati V3, che si distinguono per i parametri radio (sync V3 0x5D, non 0x4C della v2). Vedi [voce-standard-v3.md](voce-standard-v3.md) (voce standard, voce diretta, ripetitore del nodo) e [compatibilita-v2.md](compatibilita-v2.md). Quello che segue, dove parla della voce V2, è **storico**.


> **Fonte:** schermate della pagina ari.it/bandplan.html inviate dall'autore il 26/11/2026 (piano attuale, parziale). Per il 13 cm vedi anche [modulo-2g4-uart.md](modulo-2g4-uart.md), punto 9. Il documento ARI Milano del 2004 è superato dove differisce.
>
> **Regola del progetto (21/11/2026, precisata il 23/11/2026):** il band plan **non è un vincolo dello studio**: le modalità si scelgono per prestazioni e robustezza. Questa pagina serve a **scegliere i canali nello spirito radioamatoriale**, cioè dove si disturba meno. Nessun avviso di potenza ([regole-radioamatoriali.md](regole-radioamatoriali.md)).

## 1. Il 70 cm nella schermata (colonne: MHz, larghezza a −6 dB, modo, note)
| MHz | Larghezza | Modo | Note |
|---|---|---|---|
| 430,000-431,975 | 20 kHz | tutti i modi | uscite ripetitori FM 430,025-430,375 (shift 1,6 MHz, passo 12,5 kHz, RU002-RU030); ingressi 431,225-431,600 e 431,625-431,975 |
| 432,000-432,025 | 500 Hz | CW/MGM | finestra EME |
| 432,025-432,100 | 500 Hz | CW/MGM | centro CW 432,050; PSK31 432,088 |
| 432,100-432,400 | 2,7 kHz | CW/SSB/MGM | centro SSB 432,200; appoggio microonde 432,350; chiamata FSK441 432,370 |
| 432,400-432,490 | 500 Hz | CW/MGM | finestra beacon esclusiva |
| 432,491-432,493 | 500 Hz | EMGM | modi digitali sperimentali |
| 432,500-432,975 | 12 kHz | tutti i modi | nuova frequenza APRS 432,500; uscite ripetitori 432,825-433,200 |
| 433,000-433,575 | 12 kHz | FM/Digital Voice | SSTV 433,400; **chiamata Digital Voice 433,450**; **chiamata FM 433,500**; simplex FM 433,400-433,575 (passo 25 kHz) |
| **433,600-434,000** | **20 kHz** | **tutti i modi** | **433,625-433,775 canali per comunicazioni digitali**; FAX 433,700 |
| 435,000-436,000 | 20 kHz | satellite | |
| 436,000-438,000 | 20 kHz | satellite | |
Il piano finisce a 438,000 MHz nella schermata: **434-435 MHz e 438-440 MHz non compaiono** (coerente con quanto trovato in rete: in Italia 430-434 e 435-438 MHz). Il nostro riferimento 430-440 MHz resta quello dello studio; **per le prove in Italia** valgono i segmenti sopra.

Nel 2 m (in alto): 145,794-145,806 MHz comunicazioni spaziali (ISS); 145,806-146,000 finestra esclusiva satellite.

## 2. Dove cadono i nostri canali
- **Voce v2 (433,475 MHz di base):** dentro 433,000-433,575, segmento FM/Digital Voice di 12 kHz, fra la chiamata Digital Voice (433,450) e la chiamata FM (433,500). Non si cambia (la v2 non si modifica).
- **Larghezze nostre contro il piano:** il piano indica **20 kHz come massimo** in ogni segmento; i nostri modi occupano di più: R10 125 kHz, R11 62,5 kHz, R12 31,25 kHz, R13 15,6 kHz, R14 7,8 kHz, R3-R9 da 125 a 500 kHz, FSK da circa 250 a 400 kHz. Solo **R13 e R14** stanno nei 20 kHz. Per decisione dell'autore non è un vincolo, ma conviene **scegliere dove**.
- **Il segmento che meglio ci ospita è 433,600-434,000 MHz** ("tutti i modi", 20 kHz, 400 kHz in tutto), che ha già i **canali per comunicazioni digitali 433,625-433,775 (150 kHz)**. Evita le uscite e gli ingressi dei ripetitori FM (430-432, 432,825-433,200) e i segmenti stretti (CW/SSB/beacon/EME).
- **I satelliti (435-438 MHz)** sono l'altra ampia fascia, ma vanno lasciati liberi.

## 3. Tabella dei canali del profilo 0 (deciso il 26/11/2026)
> **Valori di partenza, non limiti.** Nel firmware le frequenze di T3 e T-Beam sono liberamente configurabili e quelle del modulo a 2,4 GHz sono configurabili a piacere dentro 2400-2450 MHz ([regole-radioamatoriali.md](regole-radioamatoriali.md)). Il codice in `tools/canali.py` controlla solo il campo del chip e le sovrapposizioni.

Decisioni dell'autore: **canale di incontro 433,475 MHz** (125 kHz; cambiato il 03/12/2026, prima 433,700: è anche la frequenza di partenza della voce V2) e **canale di servizio del voto a 144,900 MHz in banda 2 m** (corretto il 26/11/2026: prima 433,850 MHz, poi 144,850 MHz che è un canale dei gateway voce digitale; il voto è in [voting-isofrequenza.md](voting-isofrequenza.md)). La tabella è in [`tools/canali.py`](../tools/canali.py), provata in `tests/sim/test_canali.py`. Il `canale` del BAND-SET con profilo 0 è l'indice di questa tabella.

| Canale | Frequenza (MHz) | Larghezza max | Gradini ammessi | Uso |
|---|---|---|---|---|
| 0 | 433,475 | 125 kHz | R2, R8-R14 | incontro: beacon, polling, HELLO e trasferimenti stretti |
| 1 | 433,850 | 125 kHz | R2, R8-R14 | canale di servizio del voto (variante 70 cm) o, se la zona vota a 2 m, trasferimenti stretti con ascolto prima di parlare |
| 2 | 433,955 | 62,5 kHz | R11-R14 | trasferimenti con i gradini stretti |
| 3-15 | — | — | — | riservati (deciso il 26/11/2026): per ogni altro canale si usa la frequenza esplicita (BAND-SET-FREQ) |

- **I canali 1 e 2 stanno nel segmento 433,600-434,000 MHz** (tutti i modi, canali digitali 433,625-433,775); **il canale 0 (incontro) è a 433,475 MHz**, nel segmento della voce V2 (433,000-433,575). Guardia minima fra i canali: 11,25 kHz.
- **L'incontro (R10) è sul canale 0**, come deciso: HELLO e beacon sempre lì. I trasferimenti negoziano il canale nell'HELLO (BAND-SET con profilo 0).
- **Cosa entra in 125 kHz:** i gradini con larghezza occupata fino a 125 kHz: FSK R2 (50 kbit/s, 100 kHz di banda occupata, circa 38 kbit/s netti) e LoRa R8-R14. **Il più veloce è R2 in FSK**, poi R8 (circa 1,6 kbit/s netti).
- **Non entrano i gradini larghi:** R0, R1 (FSK 150k e 100k) e R3-R7 (LoRa 250-500 kHz) non hanno un canale nel segmento. Per i trasferimenti veloci restano il **cambio di banda a 2,4 GHz (profilo 2)** o un accordo temporaneo fra le stazioni per usare tutto il segmento (non nella tabella).
- **Il canale 1 (433,850 MHz) è il secondo canale di servizio del voto** (variante per i nodi con SX1262 o con due antenne separate); l'altro è a 144,900 MHz (2 m). Quando una zona vota a 2 m, il canale 1 è libero per i trasferimenti stretti da 125 kHz. Confronto in [voting-isofrequenza.md](voting-isofrequenza.md).
- **Il canale di servizio a 2 m, 144,900 MHz,** sta nel segmento MGM (12 kHz) dei 2 m, fra i canali liberi (punto 3b). La **terza armonica** (434,700 MHz) cade in 70 cm a circa 0,7 MHz dal canale 2: filtro passa-basso sulla radio a 2 m.
- **L'incontro a 433,475 MHz** cade nel segmento 433,000-433,575 della tabella sopra, la stessa frequenza di partenza della voce V2: voce e dati V3 si distinguono per i parametri radio (SF, banda, sincronia), non per la frequenza.

## 3b. Il 2 m (144-146 MHz) e il canale del voto (schermate del 26/11/2026)
| MHz | Larghezza | Modo | Note |
|---|---|---|---|
| 144,000-144,025 | 2,7 kHz | tutti i modi | satellite (solo downlink) |
| 144,025-144,150 | 500 Hz | CW, CW/MGM | EME 144,000-144,160; centro CW 144,050; Random MS 144,100 |
| 144,150-144,400 | 2,7 kHz | CW/SSB/MGM | Random MS SSB 144,195-144,205; centro SSB 144,300 |
| 144,400-144,490 | 500 Hz | CW/MGM | finestra esclusiva beacon |
| 144,491-144,493 | 500 Hz | EMGM | modi digitali sperimentali |
| 144,500-144,794 | 20 kHz | tutti i modi | 144,500 immagini (SSTV, fax); 144,600 dati (RTTY, MGM); 144,750 ATV (solo audio) |
| **144,794-144,9625** | **12 kHz** | **MGM** (modi generati da macchina) | **144,800 APRS**; **144,8125 / 144,8250 / 144,8375 / 144,8500 / 144,8625: gateway Internet per voce digitale** |
| 144,975-145,194 | 12 kHz | FM/Digital Voice | solo ingressi ripetitori FM (shift 600 kHz, passo 12,5 kHz) |
| 145,194-145,206 | 12 kHz | FM/Digital Voice | comunicazioni spaziali (ISS) |
| 145,206-145,5625 | 12 kHz | FM/Digital Voice | gateway FM 145,2375, 145,2875, 145,3375; **chiamata Digital Voice 145,375**; chiamata FM 145,500 |
| 145,575-145,7935 | 12 kHz | FM/Digital Voice | solo uscite ripetitori FM (shift 600 kHz) |
| 145,794-145,806 | 12 kHz | FM/Digital Voice | ISS |
| 145,806-146,000 | 12 kHz | tutti i modi | finestra esclusiva satellite |

**Cosa risulta per il canale del voto:**
- Il segmento **144,794-144,9625 MHz** è **MGM, 12 kHz**: il segmento giusto per un modo generato da macchina come il nostro voto; la FSK a 9,6 kHz di banda occupata ci sta.
- **144,8500 MHz (scelta iniziale) è uno dei cinque canali dei gateway Internet per voce digitale** (144,8125, 144,8250, 144,8375, 144,8500, 144,8625), dove trasmettono voce digitale anche continua: i VOTI da 35 ms si sovrapporrebbero.
- **Liberi** (passo 12,5 kHz): da 144,8750 a 144,9500 MHz (sette canali). **Deciso il 26/11/2026: 144,9000 MHz**, circa 27 kHz dal gateway 144,8625 e lontano dall'APRS a 144,800. Terza armonica 434,700 MHz.

## 4. 13 cm e 23 cm
- **13 cm:** tutta la fascia 2400-2450 MHz è "Satellite" nel piano attuale; ATV in 2427-2443 MHz se non c'è traffico satellitare; i segmenti digitali (2355-2365 e 2392-2400 MHz) sono sotto il campo del modulo. Dettagli e canali candidati in [modulo-2g4-uart.md](modulo-2g4-uart.md), punto 9.
- **23 cm (1,296994-1,298 GHz):** uscite ripetitori con shift 6 MHz, simplex FM, chiamata Digital Voice 1,297725, gateway Internet voce 1,297900-1,297975. Possibile banda "più performante" per voce e dati, da studiare.

## 5. Cosa non ho potuto vedere
Le schermate sono parziali: del 70 cm manca il tratto sopra 438 MHz e fra 434 e 435 MHz; del 13 cm il testo tagliato della prima nota; del 23 cm solo la parte finale.
