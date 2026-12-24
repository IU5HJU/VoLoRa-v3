# Lista dei nodi alla mobile (STUDIO, 25/12/2026)

Idea dell'autore: la mobile non sa quale nodo ha vicino. Il nodo, che e' collegato al reflector, conosce i nodi collegati (nominativo, frequenza, posizione) e li manda alla mobile **a richiesta** (tasto «Cerca nodi» nell'app, i **6 piu' vicini**). Cosi' l'operatore vede se e' sotto la copertura di un nodo e puo' provare un invio (testo, vocale, immagine) anche fuori portata per la voce.

## Decisioni dell'autore (25/12/2026)
- A richiesta, non a cadenza: meno tempo in aria. Tasto a mano nell'app.
- Il messaggio segue le regole dei messaggi: copie intercalate R10 / R5 (la scheda puo' essere in Voce o in Dati).
- **Strada A: frame nuovo nel collegamento col reflector** (non il `/status.json` via HTTP).
- **Il campo «nodo» dell'invio resta LIBERO**: la lista suggerisce soltanto; per un nodo lontano (cima di una montagna) si scrive a mano.
- **La lista si tiene nella SD del nodo** (cartella `/nodi/`), sempre disponibile in RAM; senza SD solo in RAM.
- Messaggi di servizio nascosti in chat: PRONTO (fatto), richiesta e lista dei nodi (da fare).

## Fatto (solo sul PC)
**Reflector, `reflector/nodi.patch`:** `REFL_NODI_RICHIESTA` (85, nodo V3 → reflector, `[0x3E,85]`) e `REFL_NODI` (86, reflector → nodo): `[0x3E,86,totale frame,indice,quanti,voci…]`, voce da 18 byte: nominativo compatto (6), frequenza kHz (3), latitudine e longitudine E7 (4+4, `0x80000000` = non dichiarata), flag (bit 0 = nodo V3). Solo collegamenti attivi con nominativo valido, mai chi chiede; al massimo 48 nodi, 12 per frame. Un client v2 non puo' chiedere; limiti di velocita' come gli altri frame V3. Prova: `testNodi` in `reflector/tests/test_reflector_v3.cpp`.

## Da fare
1. Nodo: chiedere la lista al reflector (`refl_client.h`), tenerla (RAM + `/nodi/` sulla SD), ordinare per distanza dalla mobile.
2. Radio: frame «richiesta nodi» (mobile → nodo) e «nodi» (nodo → mobile, i 6 piu' vicini), copie intercalate R10/R5, bit «ripetuto» per non rispondere in due.
3. Ponte Bluetooth e app: tasto «Cerca nodi», elenco con distanza e frequenza, suggerimenti nel campo «Via nodo» (campo libero).
4. Prova interop con il vero reflector (come `test_nodo_info.py`), poi su schede.
