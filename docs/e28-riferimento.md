# Moduli Ebyte E28-2G4T27SX: dati certi per comunicare (scheda di riferimento)

**Questa è la pagina da leggere prima di dire o scrivere qualunque cosa sugli E28.** Raccoglie solo ciò che è scritto nel manuale o misurato su moduli veri, e dice di ciascun dato da dove viene. Il dettaglio e le tabelle di misura sono in [`modulo-2g4-uart.md`](modulo-2g4-uart.md) (sezioni 1-3, 10, 10a, 10b, 10c); il codice è in [`tools/ebyte_e28.py`](../tools/ebyte_e28.py), [`tools/uart_frame.py`](../tools/uart_frame.py), [`app/volora_misure/uartlink.py`](../app/volora_misure/uartlink.py), [`tools/prova_e28.py`](../tools/prova_e28.py).

**Sigle dell'origine di ogni dato:**
- **[V]** misurato su due moduli veri (11-12/12/2026), moduli vicini, 17 dBm, ambiente con Wi-Fi.
- **[M]** dal manuale ufficiale v1.0 del 19/08/2020 (20 pagine), letto per il documento del 24/11/2026; **non riletto il 12/12/2026** (il sito che lo ospita ha bloccato l'accesso).
- **[PC]** provato solo sul PC con moduli finti.
- **[?]** non provato e non noto: **non si inventa**, si dice «non lo so» e si propone la prova.

## 1. Decisione di progetto (12/12/2026)
| Parametro | Valore | Origine |
|---|---|---|
| Frequenza di progetto | **2430 MHz** (CHAN 6 a 2M) | scelta dell'autore dalle prove [V]: 200/200 a 10k contro 183/200 a 2424 MHz; mediana RSSI 157 come 2424 MHz |
| Velocità d'aria | **2M FSK**, codice 7 | [V] a ritmo alto perde meno di 1M; 100/100 a ogni velocità con pausa 0,1 s |
| Seriale | **115200 8N1** | [V] a 9600 baud la seriale limita a circa 7 kbit/s |
| Potenza | **17 dBm** | prudenza tecnica con moduli vicini; 27 dBm solo con attenuatore di 20-30 dB |
| Indirizzo | 0000, trasmissione trasparente, LBT spento | [V] |
| Parola di configurazione | `C0 00 00 2F 06 07` | [V] scritta e riletta su entrambi i moduli il 12/12/2026 |

Nel codice: `ebyte_e28.REFERENCE`. **Tutto vale a distanza di pochi centimetri; a distanza non è misurato** [?]. Le misure sono chiuse per decisione dell'autore (10c): non si propongono altre scansioni.

**Nota sul piano di banda** (non è un blocco): 2430 MHz cade nella finestra 2427-2443 MHz dove il piano prevede l'ATV; era già stato detto, l'autore ha deciso. Banda di lavoro del progetto: **2400-2450 MHz**.

## 2. Configurazione del modulo (una volta sola)
- **Si scrive una volta in modo 3 e poi il modulo resta in modo 0 per sempre** [V]: la configurazione sta nella sua memoria (comando `C0`). Non servono ponticelli né riaccensioni nell'uso. I cambi di modo servivano solo a misurare.
- **Modo 3 (config): seriale fissa 9600 8N1** [M][V]. Si scrive con `python3 tools/prova_e28.py --si scrivi /dev/ttyUSBn` (di base scrive la configurazione di riferimento, rilegge e stampa).
- **Byte `C0 ADDH ADDL SPED CHAN OPTION`** [M][V]:
  - `SPED` = (parità << 6) | (indice baud << 3) | codice velocità d'aria. Parità: 00 8N1, 01 8O1, 10 8E1. Baud: 0 1200, 1 4800, 2 9600, 3 19200, 4 57600, 5 115200, 6 460800, 7 921600. Velocità d'aria: 0 autoadattiva (continua), 1 1k, 2 5k, 3 10k, 4 50k, 5 100k, 6 1M FLRC, 7 2M FSK.
  - `OPTION`: bit 7 trasmissione fissa, bit 3 LBT, bit 2 uscite push-pull, bit 1-0 potenza (0 = 27, 1 = 23, 2 = 20, 3 = 17 dBm).
  - Riferimento: `SPED` = 0x2F (8N1, 115200, 2M), `CHAN` = 6, `OPTION` = 0x07 (push-pull, 17 dBm).
  - Fabbrica [V]: `C0 00 00 13 18 04` (9600 8N1, 10k, CHAN 24 = 2424 MHz, 27 dBm).
- **Altri comandi in modo 3** [M]: `C0` scrive e salva, `C2` scrive senza salvare, `C1 C1 C1` legge, `C3 C3 C3` versione (risposta vera: `c3 00 47 10 1b 09 01 00`, **formato non decodificato**), `C4 C4 C4` riavvia.
- **Frequenza** = 2400 MHz + CHAN × passo [M][V per i valori provati]: passo 1 MHz a 1k/5k/10k, **2 MHz a 50k/100k**, **3 MHz a 1M**, **5 MHz a 2M**. Campo del modulo 2400-2500 MHz [M]; **non scende sotto 2400 MHz**. Frequenze provate [V]: 2400, 2405, 2410, 2415 (solo ascolto), 2424, 2430 MHz. **2420, 2425 e oltre 2430 MHz mai provate.** Tabella delle frequenze per velocità: sezione 10 del documento grande e `ebyte_e28.channel_mhz()`.
- **Trappola nei dati** [M]: tre byte `E2 E2 E2` o `E3 E3 E3` in trasmissione trasparente aprono per 10 s una finestra di configurazione. Il codice li evita con `uart_frame` (seme + mescolamento) [PC]. **La finestra E2 non è mai stata provata su moduli veri** [?].

## 3. Modi e ponticelli (scheda di prova dell'autore)
| Modo | M2 M1 M0 | Uso | Origine |
|---|---|---|---|
| 0 trasmissione | 1 0 0 | **funzionamento normale** | [M][V] |
| 1 RSSI | 1 0 1 | solo byte RSSI, **nessun dato** | [V] |
| 3 configurazione | 1 1 1 | scrittura/lettura, 9600 8N1 | [M][V] |
| 4 basso consumo | 0 x x | il modulo non risponde (provato con i tre chiusi) | [V] |
| 2 ranging | 1 1 0 | riservato | [M] |

**Sulla scheda dell'autore ponticello aperto = 1, chiuso = 0** [V]: modo 3 = tre aperti; **modo 0 = M2 aperto, M1 e M0 chiusi**; modo 1 = M2 e M0 aperti, M1 chiuso. Dopo ogni cambio di ponticelli la scheda si riaccende e `/dev/ttyUSB*` resta `root:root` per 10-20 s [V]: aspettare `root:dialout`.
Il cambio di modo vale solo con AUX alto [M]; **il filo AUX non è mai stato usato** [?].

## 4. Parlare con il modulo in modo 0
- **Porta**: 115200 8N1 (quello scritto nel modulo), in modo 0 è un tubo trasparente [V].
- **Frame**: `uart_frame.encode_frame(payload)` e `uart_frame.Decoder` (COBS + CRC16 + delimitatore zero + seme): **5 byte in più per frame**, **payload massimo 116 byte** per stare in un pacchetto d'aria da 121 [M]. Sui moduli veri un frame da 255 byte sul filo è arrivato intero [V]: il limite di 121 **non è emerso** e non si sa che cosa succeda oltre. I frame persi a livello di modulo lasciano un buco nel flusso: il decodificatore scarta e conta i frame con CRC errato.
- **Non c'è RSSI né SNR per pacchetto**: affermazione del documento, **non riverificata sul manuale** [?]. Si valuta il collegamento con perdita, CRC scartati, tempo di andata e ritorno (`distanza`), margine abbassando la potenza (17-27 dBm: solo 10 dB di escursione).
- **RSSI del canale (modo 1)** [V]: un byte ogni 100 ms, campione istantaneo; si guarda mediana e percentili su molti campioni. **Il significato in dBm non è calibrato** [?] (ipotesi non verificata: complemento a due, 0xa2 = −94 dBm).

## 5. Prestazioni misurate [V] (moduli vicini, 17 dBm, 2430 MHz, 115200 baud)
- **Capacità senza perdite: circa 64 kbit/s di dati utili** a 2M e 1M (frame da 250 byte, pausa 0,01 s: 2M 200/200, 1M 199/200). Il limite è la seriale a 115200 baud, non l'aria.
- **Pausa 0 fra i frame: si perde l'8,5-15,5 % a 2M e il 51-81 % a 1M**; non si sa la causa. Pause fra 0 e 0,01 s mai provate.
- **Latenza** a 2M circa 55-110 ms; a 10k circa 600-900 ms e più alta con frame lunghi. Una sola serie per riga: **nessuna prova ripetuta**.
- 10k, 9600 baud, pausa breve: 6,2 kbit/s (50 frame da 100 byte, 50/50); a ritmo alto (pausa 0,05 s, frame da 250 byte) si perde circa il 60 % dei frame [V].
- **Prova A→B del 12/12/2026 a 2430 MHz, 2M, pausa 0,1 s**: 50/50, 0 CRC scartati, latenza media 52 ms.

## 6. Limiti tecnici (non legali)
- Potenza 27, 23, 20, 17 dBm [M]; ingresso massimo del ricevitore 10 dBm [M]: a corta distanza con 27 dBm serve un attenuatore di 20-30 dB o si scende a 17 dBm.
- Alimentazione 5 V, TX fino a 500 mA [M]; UART a 3,3 V [M].
- Antenna sempre collegata prima di trasmettere.

## 7. Non provato [?]
Portata e distanza; 27 dBm con attenuatore; la prova a distanza `eco`/`distanza` (e il riquadro dell'app) con moduli veri; RSSI e SNR per pacchetto; calibrazione dBm dell'RSSI; 2420, 2425 e frequenze sopra 2430 MHz; capacità a 50k e 100k; baud sopra 115200; pause fra 0 e 0,01 s; ripetibilità; AUX e tempo di cambio modo; LBT; finestra E2; le **schede LILYGO (T3 e T-Beam) con l'E28 collegato alla loro UART**; **nessun firmware del progetto usa ancora l'E28** (`ebyte_e28.py` e `uart_frame.py` sono strumenti del PC).

## 8. Programma per il PC: `tools/e28_config.py` (12/12/2026)
`python3 tools/e28_config.py` (serve pyserial e tkinter). Rifà le operazioni del 12/12/2026: **leggi** i moduli (modo 3), **scrivi** la configurazione con la frequenza in MHz (di base la decisione: 2430 MHz, 2M, 115200, 17 dBm), **misura RSSI** del canale (modo 1), **prova A→B** (modo 0).
- **Ponticelli:** un riquadro mostra sempre i tre modi (M2 M1 M0, APERTO o CHIUSO) e **evidenzia in giallo quello richiesto**; prima di ogni operazione una finestra dice quali ponticelli mettere e aspetta OK (si può spegnere la richiesta). Aperto = 1, chiuso = 0 vale per la scheda di prova dell'autore [V].
- **Permessi:** controlla che le porte siano accessibili («Controlla permessi», e all'avvio). Dopo ogni riaccensione `/dev/ttyUSB*` resta 10-20 s `root:root` [V]: il programma **aspetta da solo** fino a 60 s. Se manca il gruppo, scrive il comando da eseguire (`sudo usermod -aG dialout $USER` e riaccedere): **non può darsi i permessi da solo** (serve root).
- **Spettro 2400-2500 MHz:** (1) barra colorata «Wi-Fi visto dal PC»: il segnale delle reti Wi-Fi che **questo computer** riceve (NetworkManager, qualità 0-100, **non dBm**; **non** è una misura del modulo e non vede Bluetooth, forni ecc.); (2) riga dei **canali Wi-Fi 1-13** (centro 2407 + 5 n MHz, larghezza nominale 20 MHz, con il numero di reti per canale); (3) riga del **modulo**: banda di lavoro 2400-2450 MHz, griglia alla velocità d'aria scelta, canale scelto con larghezza = **passo fra i canali** (dato del manuale; **la larghezza di banda occupata dal segnale del modulo non è nota** [?]) e le **misure RSSI** (mediana del byte grezzo, non dBm): le 6 del 12/12/2026 (`docs/misure/rssi-2026-12-12.csv`) e quelle nuove, salvate in `~/e28_rssi.csv`.
- **Il modulo non ha uno spettro** [V]: l'RSSI si legge un canale alla volta (modo 1), quindi la riga del modulo si riempie un punto per volta; l'attribuzione alla frequenza è quella del campo «Frequenza» (il modulo deve essere stato scritto lì).
- **Stato:** provato con moduli finti e la finestra vera (`python3 tests/app/test_e28_config.py`) [PC]. **Provato dall'autore con i moduli veri il 12/12/2026: riferisce che «funziona» [V, per sua dichiarazione].** Non ho visto i log: **non so quali funzioni** (leggi, scrivi, RSSI, prova A→B) siano state usate né con quali risultati; quando servono numeri, si incollano i log nella scheda. La scansione Wi-Fi è stata provata sul PC con le reti vere (6 reti a 2,4 GHz viste il 12/12/2026).
- **Pacchetto Ubuntu/Debian (12/12/2026):** `packaging/e28-config_0.1.0_all.deb`, costruito con `sh tools/build_deb_e28.sh`. Python puro (`Architecture: all`), dipende da `python3 (>= 3.8)`, `python3-tk`, `python3-serial` (consiglia `network-manager` per la scansione Wi-Fi). Installa il comando `e28-config` e l'icona «Moduli E28 2,4 GHz» nel menu. Installazione: `sudo apt install ./e28-config_0.1.0_all.deb`. **Provato:** `lintian` senza segnalazioni; contenuto estratto e programma avviato con il Python di sistema 3.8 (Ubuntu 20.04) con moduli finti. **NON provato:** l'installazione vera con `apt`, le versioni recenti di Ubuntu, i moduli veri. L'indirizzo del responsabile nel pacchetto è un segnaposto (`iu5hju@example.org`).
