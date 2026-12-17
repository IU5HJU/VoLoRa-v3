# MeshCom nel V3 (STUDIO, 17/12/2026)

**Stato:** studio aperto su richiesta dell'autore (IU5HJU). **Nessun codice scritto, niente provato su schede V3.** Tutto ciò che è «provato» è **della v2** (`third_party/VoLoRa-v2/docs/meshcom-testo.md`, provato in aria l'11/11/2026 con una T3 e un nodo MeshCom). La v2 non si modifica: si legge e si riusa il formato.

## 1. Che cosa c'è nella v2 (letto, non riscritto)
Un'**escursione a tempo** sulla rete di testo a 433,175 MHz. A riposo, dal menu:
1. si sceglie il testo (predefinito, con segnaposti `%C` nominativo, `%M` modo, `%F` frequenza) e il destinatario (gruppo, nominativo-SSID o `*`);
2. la radio **cambia i parametri a caldo**: 433,175 MHz, **SF11, BW250, CR4/6, sync word 0x2B, preambolo 8**; controllo del canale; **un solo invio**;
3. **ascolto** per una finestra (di base 5 min, 30-1800 s): i testi diretti al nominativo-SSID o ai gruppi scelti finiscono nella casella; risposta automatica `ackNNN` a chi chiede conferma; durante l'ascolto **la voce non si sente**;
4. alla scadenza (o con l'uscita anticipata) **rientro da solo** ai parametri di prima, senza riavvio.
- Firma automatica «(Inviato da dispositivo VoLoRa)», massimo 150 caratteri, niente graffe.
- Frame: tipo `:`, ID a 32 bit, flag/salti, percorso, destinatario, testo, HW, MOD, FCS a 16 bit. **Non** si ritrasmettono i frame degli altri.
- Codice della v2: `lib/voicecore/meshcom_frame.h` (133 righe), `text_template.*`, `startMeshcom` in `voice_node.cpp`, `setMeshcom` in `src/radio_lora.cpp`, prove `test_meshcom_frame.cpp`.
- **Non provato nemmeno nella v2:** altre schede, altre zone.

## 2. Che cosa c'è già nel V3 (letto nel codice)
- **Cambio dei parametri LoRa a caldo:** `Radio::setV2(bw, sf, cr, preambolo, sync)` e `setV3()` in `firmware/v3/src/radio_board.h` (nato per i testi V2 del nodo). Cambia solo modulazione e sync word; frequenza dal canale. **Non provato per MeshCom sulla scheda V3.**
- **Testi predeterminati** del mobile (`texts.h`, `tools/testi.py`, `docs/messaggi-v3.md`): si riusano per il corpo del messaggio.
- **Blocchi «la voce vince»** già studiati per il beacon (`docs/posizione-r10-v3.md` §4): PTT, voce in ricezione, nodo sveglio, sessione dati.
- **Manca:** il menu del mobile V3 (`docs/firmware-v3.md` riga 145 «MeshCom: manca»; `docs/pagina-configurazione-v3.md`: «non c'è nel V3»), il codec del frame, la finestra di ascolto, la casella dei testi.

## 3. Proposta di struttura (da approvare, niente è deciso)
1. **Copiare** `meshcom_frame.h` e `text_template` nel firmware V3 (come per l'audio della Heltec: copia dei file della v2, la v2 non si tocca) con le **stesse prove** contro frame veri.
2. **Un solo meccanismo di «escursione»** per tutte le uscite dal canale VoLoRa: **MeshCom** (§8 qui) e **LoRa APRS** (`docs/posizione-r10-v3.md` §8) cambiano parametri, trasmettono, ascoltano e tornano allo stesso modo. Parametri per ciascuna escursione:

| | Frequenza | SF | BW | CR | Sync | Preambolo | Fonte |
|---|---|---|---|---|---|---|---|
| MeshCom | 433,175 MHz (impostabile) | 11 | 250 | 4/6 | 0x2B | 8 | v2, provato 11/11/2026 |
| LoRa APRS | 433,775 MHz (impostabile) | 12 | 125 | 4/5 | 0x12 | 8 | repository di Guzman |

   Regole comuni: stessi blocchi della voce; canale libero; **ritorno garantito** (tempo massimo e uscita anticipata); un solo invio per escursione.
3. **Ascolto:** finestra regolabile; i testi arrivano in una casella (la v2 usa «SMS» in Morse e la busta sul display; nel V3 il modo di avviso va deciso: OLED e/o app).
4. **Comando:** il mobile V3 non ha menu: l'avvio può venire da **comando seriale**, **pagina di configurazione**, **app**. Da decidere quale.

## 4. Decisioni aperte (all'autore)
1. **Dove:** solo la **mobile** (come la v2), o anche il **nodo** come punto di ingresso/uscita (il nodo ha Wi-Fi e SD, ma la sua radio serve voce e dati)?
2. **Avvio:** comando, pagina, app, o tutti?
3. **Testi e destinatari:** gli stessi cinque testi e gli stessi destinatari di partenza della v2 (`22251`, `222`, `*`), o altri?
4. **Ascolto:** durata di partenza (v2: 5 min) e come si avvisa che è arrivato un testo (la mobile in Voce non deve perdere la chiamata: l'ascolto MeshCom la rende sorda).
5. **Risposta automatica `ackNNN`:** sì come nella v2?
6. **Schede:** T3 e T-Beam SX1278 prima; la **Heltec SX1262** è «mai provata» nel V3: si include o si rimanda?
7. **Spunta e ordine:** una spunta per escursione (MeshCom, LoRa APRS) o un solo comando «uscita»?

## 5. Prove da fare prima di dire «provato»
- Sul PC: codec del frame contro i frame veri della v2 (riuso dei vettori), blocchi di uscita, ritorno garantito (simulatore delle schede).
- Su scheda V3: cambio a caldo e ritorno con `setV2`/`setV3` (tempo e rientro sul gradino giusto), invio a un nodo MeshCom vero, ricezione di una risposta. **Queste prove non sono fatte.**
