# Voce standard V3 (Codec2 3200) per i nodi V3 — progetto

**Stato (08/12/2026): PROGETTO, nessun codice nuovo.** Decisioni dell'autore di oggi, prese con domande a scelta multipla. Niente di questo è provato su schede vere: la voce diretta V3 su cui poggia è provata solo sul PC.

## 1. Perché
Nel firmware V3 era rimasta anche la voce V2 («errore mio», dice l'autore): funziona, ma costa ~168 kB di RAM (Codec2 41, AudioIo ~75, VoiceNode 50) e sulla T3 e sulla T-Beam il margine è di pochi kB (crash osservati, vedi [voce-v2-nel-v3.md](voce-v2-nel-v3.md)). Nodi e mobili V3 si progettano da zero in V3: la v2 diventa **esperienza e documentazione**, non un vincolo.

## 2. Decisioni (08/12/2026)
| Tema | Decisione |
|---|---|
| Ruolo della v2 | **Solo esperienza.** Nuovo protocollo in aria (sync V3 0x5D, frame V3). **Nessuna compatibilità in aria** con le schede V2. Il repository e l'infrastruttura v2 **non si toccano**. |
| Profilo | **Standard bloccato: Codec2 3200 a R5, nessuna negoziazione, nessuna sessione**, PTT a turni, tutti in ascolto (broadcast per molti, come la «Diretta standard»). |
| Funzione del nodo | **Ripetitore voce V3** e **ponte via reflector V3** (la radio resta primaria: Internet non è affidabile). |
| Testi | I testi V2 (modo 7) del dialogo nodo-mobile passano ai **frame TESTO V3 14/12**; `node_v2text.h` resta solo finché serve alle prove, poi si toglie. |
| Regole fisse | Nominativo, rapporto e posizione sempre trasmessi; nessuna privacy; frequenze e potenza come in CLAUDE.md. |

## 3. Cosa si riusa dalla v2 (esperienza, non codice in aria)
Da `third_party/VoLoRa-v2/docs/protocollo.md`, `ripetitore.md`, `studio-ripetitore.md`:
- **Pacchetto da 0,48 s = 12 frame Codec2 da 40 ms** (192 byte di audio a 3200).
- **Turno massimo 30 s**, **PTT**, **CAD prima di trasmettere**, pausa fra pacchetti.
- **Nominativo in START/END e ripetuto periodicamente**, posizione nello START (7 byte), flag **RELAYED**.
- **Parità XOR 1 ogni 4** pacchetti: da rivalutare (costa il 25 % di aria; in V3 si decide con le prove di perdita).
- **Ripetitore a due schede RX/TX**: in V3 il nodo ha una radio sola (T3) e arbitra fra voce e dati: l'arbitro è già scritto ([tools/sim_arbitro.py](../tools/sim_arbitro.py)).
- **Profili Standard/Range/Messaggio**: qui si tiene **solo Standard**.
Lezioni negative: la RAM (un solo oggetto voce, niente VoiceNode a 50 kB), il comando via seriale/BLE che tiene buffer fissi, il riavvio per cambiare modo.

## 4. Formato proposto (da confermare)
Si riusa il **frame VOCE 14/13** della voce diretta ([voce-diretta-portata.md](voce-diretta-portata.md) §8) con **modo = 0 fisso (3200 a R5)**, senza VOCE_SESS 14/14:
`0x3E 0x0D | flag (START, ultimo, modo=0) | sequenza | [solo START: nominativo 6 + posizione 7 + rapporto 5] | audio 192`.
Frame da 196 byte (214 con START), in aria 0,16 s, **occupazione 33 %**. Da fissare: nominativo anche ogni N pacchetti per chi entra a metà turno; flag RELAYED per il ripetitore; identificativo di turno per la deduplica fra nodo e ponte.

**Passo 1 fatto sul PC (08/12/2026):** [tools/voce_standard.py](../tools/voce_standard.py) e [tests/sim/test_voce_standard.py](../tests/sim/test_voce_standard.py). Scelte del riferimento:
- **RELAYED = bit 5 del flag** del frame VOCE 14/13 (la voce diretta V3 scarta i frame con quel bit, perché riservato: nessuna confusione fra le due voci). Un frame RELAYED non si ripete mai.
- **START nel pacchetto 0 e ogni 10** (come la v2): chi entra a metà turno sente l'audio subito e ha il nominativo al prossimo START (al massimo 4,8 s).
- **Deduplica per (turno, sequenza):** la copia ripetuta arriva entro 0,3 s dall'originale ed è scartata; un seq 0 già visto dopo più di 0,3 s è un nuovo turno; fine turno dal flag o dopo 1,5 s di silenzio.
- **Un solo ripetitore per turno.** La prima versione (elezione a slot casuali da 20 ms a ogni pacchetto) **peggiorava con il numero di ripetitori** per le collisioni: consegna a un ascoltatore lontano 81 % con 1, 77 % con 2, 71 % con 3, 65 % con 4. Con **un ripetitore per turno** (il primo che vince l'elezione al pacchetto 0; gli altri, sentita la sua copia RELAYED, tacciono fino a fine turno) resta 80-81 % con 1-4 ripetitori e le collisioni scendono sotto l'1 %. Simulazione con perdita 10 % per ogni collegamento, tutti i ripetitori a portata fra loro: non copre ripetitori fuori portata fra loro (lì ne servono più d'uno, regola del gruppo).
- **Tempi:** la copia ripetuta (6 slot da 20 ms + 0,169 s di aria) finisce in 0,458 s, prima del pacchetto dopo del mobile (0,48 s): è stretto, **da verificare in aria** (commutazione TX/RX e preambolo reali).

## 5. Il nodo
1. **Ripetitore:** riceve un turno, lo ritrasmette sulla stessa frequenza a pacchetti, con le regole del gruppo di ripetitori ([simulatore-mesh.md](simulatore-mesh.md)); marca RELAYED; un solo ripetitore per turno (elezione/voting via radio, [voting-isofrequenza.md](voting-isofrequenza.md)).
2. **Ponte reflector V3:** un turno è un oggetto a flusso (non un NOBJ): da definire come busta (sottotipo nuovo accanto a REFL_INOLTRO 81), con limiti del reflector (~1200 buste/min: a 0,48 s per pacchetto un turno da 30 s sono ~63 buste) e **deduplica** radio/Internet.
3. **Arbitro radio:** voce in precedenza assoluta sui dati (già deciso).
4. **RAM:** un solo percorso voce V3 (`voice_direct_board.h`: AudioIo + Codec2, senza VoiceNode); la V2 esce dall'ambiente nodo.

## 6. Piano
1. (PC, **fatto**) `tools/voce_standard.py` riferimento: frame fisso, turno, deduplica, RELAYED; ancora da fare i vettori per il C++.
2. (PC) simulatore: ripetitore a più nodi + ponte reflector con perdita e doppio percorso.
3. (C++) `firmware/v3/src/voice_std.h` + prove contro i vettori; misura RAM prevista.
4. Testi nodo-mobile su TESTO 14/12; rimozione di `node_v2text.h`.
5. Scheda: una T3 e un mobile V3, **prima solo in aria a corto raggio**, poi ripetitore, poi ponte.
Aggiornare allora anche `docs/compatibilita-v2.md` e la regola in CLAUDE.md («i nodi continuano a usare la V2 per la voce»): **non più valida per i nodi V3 dopo questa decisione**.

## 7. Provato / non provato
- Provato sul PC: frame VOCE 14/13 e scala dei modi (vettori contro il riferimento), voce diretta fra due mobili simulati.
- **Non provato su scheda:** tutto l'audio V3, la RAM, il ripetitore V3, il ponte, la coesistenza con le V2 vicine sulla stessa frequenza (le V2 non decodificano i frame V3).
