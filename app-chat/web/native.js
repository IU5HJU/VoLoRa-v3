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
        ['permessi', 'cerca', 'scegli', 'scollega', 'stato', 'diario', 'diarioSvuota', 'esci', 'aggiorna', 'versione', 'inbox', 'inboxDati', 'inboxTogli', 'invia', 'locatore', 'annulla'].forEach(function (m) { P[m] = function (o) { return c.nativePromise('VoloraChat', m, o || {}); }; });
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
    // oggetto binario (immagine): dati come ArrayBuffer, meta {w, h, ends}
    inviaOggetto: function (id, dest, kind, ab, meta) {
      var u = new Uint8Array(ab), bin = '';
      for (var i = 0; i < u.length; i += 8192) bin += String.fromCharCode.apply(null, u.subarray(i, i + 8192));
      return P.invia({ id: id, dest: dest, kind: kind, b64: btoa(bin), w: meta.w || 0, h: meta.h || 0, ends: meta.ends || [], nome: '' });
    },
    invia: function (id, dest, testo) { return P.invia({ id: id, dest: dest, testo: testo }); },
    onInvio: function (f) { if (P) P.addListener('invio', f); },
    versione: async function () { return P.versione(); },
    aggiorna: function (f) { P.addListener('aggiorna', f); return P.aggiorna(); },
    diarioSvuota: function () { return P.diarioSvuota(); },
    diario: async function () { var r = await P.diario(); return r.testo || ''; }
  };
  if (P) {
    P.addListener('stato', diffondi);
    window.VLBle.rileggi().catch(function () { /* servizio non ancora pronto */ });
  }
})();
