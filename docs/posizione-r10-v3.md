# Posizione automatica della mobile a R10 (STUDIO, 16/12/2026, decisioni del 17/12/2026)

**Stato:** idea dell'autore (IU5HJU), studiata; **le sei decisioni aperte sono state approvate il 17/12/2026 (§5).** **Nessun codice scritto, niente provato su schede.** I numeri sono calcolati dai tempi d'aria già in `docs/hello-r10-nodo-v3.md` (HELLO da 17-20 byte a R10 = 1,32 s). Nominativo e posizione si trasmettono sempre (`docs/regole-radioamatoriali.md`): qui non si decide *se*, ma *quando*.

## 1. L'idea
Il nodo a riposo ascolta a R10. La mobile può mandargli da sola **nominativo + posizione** a R10, a tempi scanditi da un contatore:
- **ferma:** ogni 10 minuti;
- **in movimento:** ogni 20 metri.
Il nodo inoltra al registro delle posizioni del reflector (`tools/track_store.h`, `setPositionHandler`): la traccia compare sulla mappa senza lavoro nuovo.

## 2. Costo in tempo d'aria (calcolo)
- Un fotogramma ≈ 1,32 s a R10.
- Fermo, 1 invio/10 min: **0,22 %**. Trascurabile.
- «Ogni 20 m» da solo **non regge**: a 50 km/h (14 m/s) sarebbe un invio ogni 1,4 s.
- Regola proposta: spostamento ≥ 20 m **e** almeno T secondi dall'ultimo invio. Con T = 60 s: 2,2 % per mobile in movimento; con T = 30 s: 4,4 %.
- Tre o quattro mobili in movimento nella stessa zona: 7-9 % (T = 60 s) del canale R10, che serve anche a HELLO e dati. **Punto da misurare.**

## 3. Collisioni
- Nessun ACK (come l'HELLO di sveglia): una posizione persa si recupera con la successiva.
- Controllo del canale (CAD) prima di trasmettere.
- Sfasamento fisso calcolato dal nominativo (hash mod periodo), come i turni dall'orologio del progetto: due mobili ferme non partono insieme.
- Il nodo è half-duplex: mentre riceve una posizione non sente altro. Per questo T non va troppo basso.

## 4. Il blocco quando la mobile è in Voce (il punto da studiare)
**Regola base: la voce vince.** L'invio automatico parte solo se, nello stesso momento:
1. il PTT non è premuto;
2. non si sta ricevendo voce;
3. non è visto il segnale «nodo sveglio» (flag RELAYED) negli ultimi 40 s (la tenuta del nodo).

Se è bloccato, **l'invio non si perde: resta in attesa** e parte appena le condizioni tornano vere (solo l'ultima posizione, non una coda).

| Mobile | Nodo | Come parte la posizione |
|---|---|---|
| Dati | a riposo R10 | a R10, la mobile è già lì: nessun costo |
| Dati | in sessione dati con la mobile | niente beacon: la sessione porta già la posizione |
| Voce, nessuno parla | a riposo R10 | breve uscita a R10 (~1,5 s: 1,3 s di trasmissione + cambio gradino), poi ritorno a R5. In quel tempo la mobile non sente una chiamata |
| Voce, qualcuno parla | sveglio a R5 | il nodo non ascolta R10: **niente beacon R10**. La posizione c'è già nel pacchetto 0 di ogni PTT |

**Correzione (16/12/2026, su indicazione dell'autore):** a R5 in Voce le mobili mandano **sempre** la posizione. Sta nel pacchetto 0 (START senza audio, 22 byte: nominativo, posizione, rapporto) all'inizio di **ogni** trasmissione (`docs/voce-standard-v3.md`, righe sul START e §«Pacchetto 0»). Quindi la posizione in Voce c'è già a ogni PTT; il beacon automatico serve solo **fra un PTT e l'altro**, quando la mobile è in Voce ma nessuno parla da molto. Non c'è nessun difetto da risolvere con questa idea.

## 5. Decisioni dell'autore (17/12/2026: tutte le proposte approvate)
1. **Intervalli:** fermo ogni **10 min**; in movimento spostamento **≥ 20 m e ≥ 60 s** dall'ultimo invio; i 60 s sono il valore di partenza, **regolabile**.
2. **Mobile in Voce, nodo a riposo, nessun PTT da tempo:** la breve uscita a R10 (~1,5 s) è ammessa **solo se** la mobile è ferma da più di 10 min e non c'è PTT né voce da sentire. In movimento vale la regola dei 60 s di §1.
3. **Nessun nodo in ascolto:** la mobile manda solo se ha sentito un nodo (BEACON o copia RELAYED) negli ultimi **15 min**. In una zona nuova la prima posizione parte dopo aver sentito un nodo.
4. **Soglia «fermo»:** fermo se in 60 s lo spostamento è sotto **20 m** (rumore del GPS, 0,33 m/s). Il rumore del GPS vero non è misurato: da vedere nei log.
5. **Frame:** BEACON tipo 13 con un **sottotipo «posizione»**: 7 B (BEACON) + 1 B (tipo) + 7 B (`kPositionBytes`, `position.h`) = **15 B**. Tempo in aria a R10 calcolato (BW125 SF12 CR4/5, preambolo 8, intestazione e CRC, LDRO): **1,155 s** (con la stessa formula il HELLO da 19 B dà 1,319 s, come misurato). I decoder vecchi lo scartano, come per il BEACON «torno a R10». Da scrivere in `mesh_group.h`.
6. **+20 dBm solo per il beacon:** con 15 B (1,155 s) l'1 % di tempo d'aria vuol dire **un invio ogni ≥ 116 s**. Quindi il +20 vale **da fermo** (10 min = 0,19 %) e **in movimento solo con intervallo ≥ 116 s**; con 60 s (1,9 %) si resta a +17 dBm. Servono ~120 mA: alimentazione e calore da misurare. Il BOOST oggi è sempre spento all'avvio e non si salva: va definito un livello legato al solo beacon.

**Numeri aggiornati col frame da 15 B:** fermo 0,19 %; in movimento a 60 s 1,9 %, a 30 s 3,9 %; tre o quattro mobili in movimento a 60 s: 6-8 % del canale R10 (**da misurare**).

## 7. Misure da fare prima di scrivere codice
- Tempo d'aria vero del fotogramma di posizione a R10.
- Quante mobili in movimento regge un nodo a R10 senza perdere HELLO.
- Perdita di una chiamata voce durante la breve uscita a R10.
