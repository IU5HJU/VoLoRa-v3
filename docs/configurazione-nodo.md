# Configurazione di un nodo (scelta del sysop)

> **Nota del 08/12/2026 — la voce V2 è abbandonata nel firmware V3** (per snellire il firmware: la voce V2 chiede circa 168 kB di RAM, vedi [voce-standard-v3.md](voce-standard-v3.md)). Il nodo ripete la **voce standard V3** (comandi `RIPETITORE ON|OFF|STATO`): niente Codec2 né audio, ISO frequenza fra nodi distanti e frequenze diverse per nodi che si ascoltano.


> **Principio (26/11/2026).** Un nodo V3 si può usare **come un nodo v2, con le solite funzioni**; in più ha una **capacità maggiore di relazionarsi con gli altri nodi e con le radio mobili** grazie alle caratteristiche del protocollo V3 (beacon, polling, ripetizione a gruppo, voto, immagini, cambio di banda).

> **Stato (26/11/2026): schema e regole scritti e provati sul PC** ([`tools/config_nodo.py`](../tools/config_nodo.py), `tests/sim/test_config_nodo.py`). **Non c'è ancora un firmware V3 né una pagina di configurazione**: la scelta si farà con le spunte del firmware (e della pagina di installazione). Nessuna parte è provata su schede.

Il nodo deve rispettare la **v2** (l'infrastruttura v2 non si modifica) e fare quello che il **V3** chiede. Il sysop decide, secondo l'installazione e la necessità di ogni nodo, **due cose indipendenti**.

## 1. Il ruolo, per protocollo (v2 e V3 si scelgono separatamente)
| | Gateway | Pappagallo |
|---|---|---|
| **v2** (solo infrastruttura: il reflector v2, che non si modifica) | Con Internet la voce passa dal reflector, che la traduce fra v2 e V3 ([reflector-v3.md](reflector-v3.md); lato nodo fatto sul PC, mai su schede): quella che arriva dalla rete il nodo la trasmette come voce standard V3, quella che arriva via radio la manda a Internet | Solo radio: ripete la voce standard V3 |
| **V3** (immagini, mesh, richieste ai nodi) | Con Internet manda la comunicazione al **reflector V3**; **senza Internet ripete nella rete mesh** verso gli altri nodi | Solo radio: memorizza e ripete in locale, senza usare la mesh |

Quattro combinazioni possibili: **gateway v2 e V3**, **gateway solo v2** (V3 pappagallo), **gateway solo V3** (v2 pappagallo), **isolato** (pappagallo per entrambi). Un gateway **senza Internet ripiega da solo** (v2: pappagallo; V3: mesh): Internet è solo un aiuto. Il **reflector V3 non esiste ancora**: da definire (il reflector v2 non si modifica).

| Ruolo v2 / V3 | Con Internet: v2, V3 | Senza Internet: v2, V3 |
|---|---|---|
| gateway / gateway | gateway v2, reflector V3 | pappagallo, mesh |
| gateway / pappagallo | gateway v2, pappagallo | pappagallo, pappagallo |
| pappagallo / gateway | pappagallo, reflector V3 | pappagallo, mesh |
| pappagallo / pappagallo | pappagallo, pappagallo | pappagallo, pappagallo |

## 2. La topologia (le radio e le frequenze)
| Topologia | Radio | Frequenze |
|---|---|---|
| **Singola** (isofrequenziale, la situazione di partenza) | una scheda | **una**: la frequenza del nodo (di partenza 433,475 MHz) |
| **Doppia** | due schede: nodo + radio del **voto** | frequenza del nodo e frequenza del **voto** (144,900 MHz con SX1278 e una sola antenna, oppure 433,850 MHz con qualunque chip) |
| **Tripla** | tre radio: nodo + voto + **2,4 GHz** per le immagini ad alta velocità | nodo, voto e 2,4 GHz (modulo Ebyte; frequenza sulla griglia del modulo, dentro 2400-2450 MHz) |

**Cosa controlla la configurazione** (`validate`): nominativo valido; frequenze nel campo del chip (l'SX1262 non fa il voto a 144,900 MHz); la frequenza del voto diversa da quella del nodo; **singola** senza voto né 2,4 GHz; **doppia** con il voto e senza 2,4 GHz; **tripla** con tutte e tre; il 2,4 GHz sulla griglia del modulo e dentro la banda.

**Avvisi:** scheda singola: la radio ascolta **un profilo alla volta** (voce standard a R5 oppure dati a R10), quindi il nodo a riposo sta a R10 e passa a R5 solo per la voce ([hello-r10-nodo-v3.md](hello-r10-nodo-v3.md)); gateway v2 senza reflector configurato: lavora da pappagallo; gateway V3: il reflector V3 non esiste ancora.

## 3. Cosa annuncia il nodo (frame NODO)
La configurazione diventa le **capacità** del frame NODO (un byte, [mesh-v3.md](mesh-v3.md), punto 8c): bit 0 voto a 2 m, bit 1 voto a 70 cm, bit 2 collegamento a 2,4 GHz, bit 3 gateway v2, bit 4 gateway V3. Sono **informazioni per i vicini**, non promesse: nulla dipende da Internet.

## 4. Esempio di file di configurazione (JSON)
```json
{
  "nominativo": "IU5HJU",
  "attesa_fine_qso_min": 10,
  "lock_v2": false,
  "forza_v3_da": 0,
  "chiave_sysop_hex": "00112233445566778899aabbccddeeff",
  "v2_ruolo": "gateway",
  "v3_ruolo": "pappagallo",
  "topologia": "singola",
  "chip": "SX1278",
  "freq_nodo_khz": 433475,
  "profilo_v2": "messaggio",
  "reflector_v2": "reflector.example.org"
}
```

## 5. L'ascolto della scheda singola
Una radio ascolta **un profilo alla volta**: la voce standard V3 (R5) e i dati V3 (R10 e gradini) non si sentono insieme. Il nodo a riposo ascolta a **R10**; un HELLO R10 «voce» lo sveglia a R5 per la voce, con tenuta di 40 s (regolabile), poi manda un BEACON a R5 e torna a R10. La voce vince sui dati. Le regole sono in [hello-r10-nodo-v3.md](hello-r10-nodo-v3.md) §3 e §17 e in [ascolto-gradini-turni-v3.md](ascolto-gradini-turni-v3.md) (arbitro voce/dati).

## 6. La pagina di configurazione (site/nodo.html)
**Decisa il 26/11/2026:** la configurazione si fa con una **pagina web nella pagina di installazione** (GitHub Pages): [`site/nodo.html`](../site/nodo.html), raggiungibile dalla pagina di installazione del firmware. Un modulo con le spunte (ruolo gateway/pappagallo per v2 e V3, topologia, radio e frequenze, profilo, attesa, lock, comando forzato da mobile e/o nodo, chiave SYSOP) **controlla** la configurazione con le stesse regole di `tools/config_nodo.py` e produce `nodo.json`. Tutto resta nel browser; **la chiave SYSOP si genera nel browser** (16 byte casuali) e non viene inviata a nessuno. **Non scrive ancora sulla scheda**: manca il firmware V3 che legga il file; la scrittura per seriale dal browser (Web Serial) si farà quando il firmware esiste. Provata con Playwright (`tests/page/run_nodo.js`) e con un controllo incrociato in `tests/sim/test_config_nodo.py`.

## 6b. Modalità BOOST (+20 dBm)
La pagina ha la sezione 4: casella **BOOST** (estremo, con rischio) con la conferma "ho letto il rischio e lo accetto"; i campi `boost` e `boost_rischio_accettato` finiscono nel JSON. Senza conferma la configurazione non è valida; l'avviso tecnico resta visibile. Di base +17 dBm. Dettagli in [boost.md](boost.md).

## 7. Punti aperti
- ~~**"Nodo con gateway con seconda scheda":**~~ **Deciso il 26/11/2026:** la seconda scheda è la **radio del voto** (topologia doppia); il gateway Internet lo fa la scheda principale con il suo Wi-Fi.
- ~~**Una radio ascolta un profilo alla volta:**~~ **Deciso il 14/12/2026:** il nodo a riposo sta a R10 e passa a R5 solo per la voce (punto 5).
- **Il reflector V3:** deciso che **sostituirà il reflector v2**; **progettato** in [reflector-v3.md](reflector-v3.md). Il gateway V3 si dichiara nei HELLO e KEEPALIVE e manda l'annuncio delle stazioni sentite; il lato nodo (firmware) è da scrivere.
- ~~**Pagina di configurazione**~~ **Fatta** (punto 6), senza scrittura sulla scheda.
- ~~**Gestione delle chiavi** del sysop~~ **Deciso il 26/11/2026: una chiave per nodo** (16 byte, generata dalla pagina, scritta nella configurazione); cambio con la pagina e riscrittura via seriale o web. **Deciso il 26/11/2026: la chiave si cambia solo da seriale o web, mai via radio.**
- ~~**Comando forzato che interrompe un QSO**~~ **Deciso il 26/11/2026: mai.**
- **Da verificare con le schede:** durata dei turni (quanti pacchetti v2 si perdono all'ingresso in modo v2), tempo di commutazione della radio fra i due profili.
