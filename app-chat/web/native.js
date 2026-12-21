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
        ['permessi', 'cerca', 'scegli', 'scollega', 'stato', 'diario', 'esci', 'aggiorna', 'versione'].forEach(function (m) { P[m] = function (o) { return c.nativePromise('VoloraChat', m, o || {}); }; });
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
    versione: async function () { return P.versione(); },
    aggiorna: function (f) { P.addListener('aggiorna', f); return P.aggiorna(); },
    diario: async function () { var r = await P.diario(); return r.testo || ''; }
  };
  if (P) {
    P.addListener('stato', diffondi);
    window.VLBle.rileggi().catch(function () { /* servizio non ancora pronto */ });
  }
})();
