// Ponte verso la parte NATIVA di Android (plugin VoloraChat, passo 3a). Fuori da Android (anteprima nel browser, prove sul PC) `VLBle.disponibile` e' falso e non succede nulla.
// Nessuna richiesta di rete: il plugin parla solo con il Bluetooth del telefono.
(function () {
  'use strict';
  var P = null;
  try {
    var c = window.Capacitor;
    if (c && c.isNativePlatform && c.isNativePlatform()) {
      if (c.registerPlugin) P = c.registerPlugin('VoloraChat');
      else if (c.nativePromise) {
        // Senza il pacchetto core (l'app non usa un bundler) il ponte nativo di Capacitor offre comunque nativePromise e addListener: bastano a chiamare il plugin per nome (21/12/2026: senza questo il telefono diceva «solo nell'app per Android»).
        P = { addListener: function (n, f) { return c.addListener('VoloraChat', n, f); } };
        ['permessi', 'cerca', 'scegli', 'scollega', 'stato', 'diario', 'diarioSvuota', 'puntiTx', 'puntiTxSvuota', 'nodi', 'reflector', 'viste', 'telFatti', 'esci', 'aggiorna', 'versione', 'inbox', 'inboxDati', 'inboxTogli', 'invia', 'locatore', 'annulla', 'comando', 'diarioRiga', 'microfono', 'registra', 'fermaRegistra', 'riproduci', 'fermaRiproduci'].forEach(function (m) { P[m] = function (o) { return c.nativePromise('VoloraChat', m, o || {}); }; });
      }
    }
  } catch (e) { P = null; }
  var ascoltatori = [], ultimo = { stato: 'spento', dettaglio: '', addr: '', nome: '', mtu: 0, ricolleghi: 0, etaS: 0 };
  function diffondi(s) { ultimo = s; ascoltatori.forEach(function (f) { try { f(s); } catch (e) { /* ascoltatore guasto */ } }); }
  window.VLBle = {
    disponibile: !!P,
    ultimo: function () { return ultimo; },
    onStato: function (f) { ascoltatori.push(f); },
    rileggi: async function () { if (!P) return ultimo; var s = await P.stato(); diffondi(s); return s; },
    permessi: function () { return P.permessi(); },
    cerca: async function () { var r = await P.cerca(); return r.schede || []; },
    scegli: async function (addr, nome) { var s = await P.scegli({ addr: addr, nome: nome || '' }); diffondi(s); return s; },
    scollega: async function () { var s = await P.scollega(); diffondi(s); return s; },
    esci: function () { return P.esci(); },
    locatore: async function (l) { var s = await P.locatore({ loc: l || '' }); diffondi(s); return s; },
    // cassetta degli arrivi: elenco, contenuto (ArrayBuffer), rimozione; onArrivo = e' arrivato qualcosa mentre la pagina e' viva
    inbox: async function () { if (!P) return []; var r = await P.inbox(); return r.arrivi || []; },
    inboxDati: async function (n) { var r = await P.inboxDati({ n: n }); var s = atob(r.b64 || ''), u = new Uint8Array(s.length); for (var i = 0; i < s.length; i++) u[i] = s.charCodeAt(i); return u.buffer; },
    inboxTogli: function (n) { return P.inboxTogli({ n: n }); },
    onArrivo: function (f) { if (P) P.addListener('arrivo', f); },
    // invio di un testo (3c1): invia(id, destinatario, testo) risponde subito (o rifiuta); l'esito arriva con onInvio({id, fase, pct, esito, codice, motivo})
    annulla: function () { return P.annulla(); },
    // vocale nativo (passo 4a): registra() / fermaRegistra(annulla) -> {vuoto, ms, frames, dati: ArrayBuffer}; riproduci(ArrayBuffer); eventi di livello e di fine riproduzione
    microfono: function () { return P.microfono(); },
    registra: function () { return P.registra(); },
    fermaRegistra: async function (annulla) { var r = await P.fermaRegistra({ annulla: !!annulla }); if (r.vuoto) return { vuoto: true }; var s = atob(r.b64), u = new Uint8Array(s.length); for (var i = 0; i < s.length; i++) u[i] = s.charCodeAt(i); return { vuoto: false, ms: r.ms, frames: r.frames, dati: u.buffer }; },
    riproduci: function (ab) { var u = new Uint8Array(ab), bin = ''; for (var i = 0; i < u.length; i += 8192) bin += String.fromCharCode.apply(null, u.subarray(i, i + 8192)); return P.riproduci({ b64: btoa(bin) }); },
    fermaRiproduci: function () { return P.fermaRiproduci(); },
    onLivello: function (f) { if (P) P.addListener('livello', f); },
    onRiproduzione: function (f) { if (P) P.addListener('riproduzione', f); },
    // oggetto binario (immagine): dati come ArrayBuffer, meta {w, h, ends}
    inviaOggetto: function (id, dest, kind, ab, meta) {
      var u = new Uint8Array(ab), bin = '';
      for (var i = 0; i < u.length; i += 8192) bin += String.fromCharCode.apply(null, u.subarray(i, i + 8192));
      return P.invia({ id: id, dest: dest, kind: kind, b64: btoa(bin), w: meta.w || 0, h: meta.h || 0, ends: meta.ends || [], nome: '' });
    },
    invia: function (id, dest, testo) { return P.invia({ id: id, dest: dest, testo: testo }); },
    // messaggio corto come pacchetto autonomo con ACK (C_MSG_SEND, 22/12/2026); meshcom = modo compatibile (ASCII, 150 caratteri)
    scrivi: function (t) { try { if (P) P.diarioRiga({ testo: String(t) }).catch(function () { /* senza diario */ }); } catch (e) { /* senza diario */ } },
    comando: function (t) { return P.comando({ testo: t }); },
    inviaMsg: function (id, dest, testo, meshcom, via) { return P.invia({ id: id, dest: dest, testo: testo, msg: true, meshcom: !!meshcom, via: via || '' }); },
    onInvio: function (f) { if (P) P.addListener('invio', f); },
    onFase: function (f) { if (P) P.addListener('fase', f); },
    versione: async function () { return P.versione(); },
    aggiorna: function (f) { P.addListener('aggiorna', f); return P.aggiorna(); },
    diarioSvuota: function () { return P.diarioSvuota(); },
    reflStato: async function (url) { if (!P) throw new Error('solo nell\'app per Android'); var r = await P.reflector({ url: url }); return r.testo || ''; },
    nodi: async function () { if (!P) return ''; var r = await P.nodi(); return r.testo || ''; },
    puntiTx: async function () { if (!P) return ''; var r = await P.puntiTx(); return r.testo || ''; },
    telFatti: async function () { if (!P) return []; var r = await P.telFatti(); return (r.ids || '').split(',').filter(Boolean).map(Number); },
    viste: async function () { if (!P) return ''; var r = await P.viste(); return r.testo || ''; },
    puntiTxSvuota: function () { return P ? P.puntiTxSvuota() : Promise.resolve(); },
    diario: async function () { var r = await P.diario(); return r.testo || ''; }
  };
  if (P) {
    P.addListener('stato', diffondi);
    window.VLBle.rileggi().catch(function () { /* servizio non ancora pronto */ });
  }
})();
