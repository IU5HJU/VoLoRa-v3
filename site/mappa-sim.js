// Simulatore dei dati della mappa (fase 1): stazioni e rapporti inventati, con nominativi finti.
// NON e' traffico reale: serve a provare grafica e interazione. Genera gli stessi rapporti
// che in seguito produrra' il collettore sul reflector (vedi mappa-core.js e docs/mappa-interattiva.md).
(function (root) {
  'use strict';

  var Core = root.MappaCore || (typeof require !== 'undefined' ? require('./mappa-core.js') : null);

  // generatore pseudo-casuale con seme (prove ripetibili)
  function rng(seed) {
    var s = seed >>> 0;
    return function () {
      s = (s + 0x6D2B79F5) >>> 0;
      var t = s;
      t = Math.imul(t ^ (t >>> 15), t | 1);
      t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
      return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    };
  }

  // Nominativi finti (I0 non e' assegnato): nessun riferimento a persone reali.
  function stations() {
    return [
      { id: 'REFLECTOR', kind: 'reflector', name: 'Reflector (SIM)', lat: 44.22, lon: 11.45, pos: 'QTH' },
      { id: 'N1', kind: 'nodo', name: 'I0AAA-N1 Firenze', lat: 43.78, lon: 11.25, pos: 'QTH', internet: true },
      { id: 'N2', kind: 'nodo', name: 'I0BBB-N2 Prato', lat: 43.88, lon: 11.10, pos: 'QTH', internet: true },
      { id: 'N3', kind: 'nodo', name: 'I0CCC-N3 Empoli', lat: 43.72, lon: 10.95, pos: 'QTH', internet: true },
      { id: 'N4', kind: 'nodo', name: 'I0DDD-N4 Mugello', lat: 44.00, lon: 11.37, pos: 'QTH', internet: false },
      { id: 'M1', kind: 'mobile', name: 'I0MA', lat: 43.80, lon: 11.20, pos: 'GPS' },
      { id: 'M2', kind: 'mobile', name: 'I0MB', lat: 43.85, lon: 11.05, pos: 'GPS' },
      { id: 'M3', kind: 'mobile', name: 'I0MC', lat: 43.70, lon: 11.00, pos: 'GPS' },
      { id: 'M4', kind: 'mobile', name: 'I0MD', lat: 43.95, lon: 11.30, pos: 'GPS' },
      { id: 'M5', kind: 'mobile', name: 'I0ME', lat: 43.75, lon: 11.15, pos: 'QTH' }
    ];
  }

  function dist2(a, b) { var dx = a.lat - b.lat, dy = (a.lon - b.lon) * 0.72; return dx * dx + dy * dy; }

  // Crea il simulatore. opts: { seed, now() } ; restituisce { stations, step(dtMs) -> {moved, started[]} }
  function create(opts) {
    opts = opts || {};
    var rand = rng(opts.seed == null ? 1 : opts.seed);
    var list = stations();
    var byId = {}; list.forEach(function (s) { byId[s.id] = s; });
    var nodes = list.filter(function (s) { return s.kind === 'nodo'; });
    var mobiles = list.filter(function (s) { return s.kind === 'mobile'; });
    var counter = 0, clock = 0, next = 1500;

    function nearestNode(m, needNet) {
      var c = nodes.filter(function (n) { return !needNet || n.internet; });
      c.sort(function (a, b) { return dist2(a, m) - dist2(b, m); });
      return c[0];
    }
    function pick(a) { return a[Math.floor(rand() * a.length)]; }

    function makeReport() {
      var m = pick(mobiles), r = rand(), id = 'E' + (++counter);
      var rep = { id: id, t0: clock, dur: 2500 + Math.floor(rand() * 4500), src: m.id, hops: [], internet: false, tx_nodes: [], dst: null, dst_node: null, mode: 'voce' };
      if (r < 0.45) {                       // voce v2 in rete: mobile -> nodo RX -> reflector -> altri nodi TX
        var rx = nearestNode(m, true);
        rep.hops = [rx.id]; rep.internet = true;
        rep.tx_nodes = nodes.filter(function (n) { return n.internet && n.id !== rx.id; }).map(function (n) { return n.id; });
      } else if (r < 0.65) {                // voce con un ripetitore/nodo senza Internet (pappagallo): solo radio
        rep.hops = [nearestNode(m, false).id];
      } else if (r < 0.80) {                // testo in rete
        var rx2 = nearestNode(m, true);
        rep.mode = 'testo'; rep.dur = 1200; rep.hops = [rx2.id]; rep.internet = true;
        rep.tx_nodes = nodes.filter(function (n) { return n.internet && n.id !== rx2.id; }).map(function (n) { return n.id; });
      } else if (r < 0.92) {                // V3 indirizzato via nodo, senza Internet
        var d = pick(mobiles.filter(function (x) { return x.id !== m.id; }));
        rep.mode = 'v3'; rep.hops = [nearestNode(m, false).id]; rep.dst = d.id;
      } else {                              // V3 indirizzato via nodo e Internet fino a un altro nodo
        var d2 = pick(mobiles.filter(function (x) { return x.id !== m.id; }));
        var rx3 = nearestNode(m, true), tx3 = nearestNode(d2, true);
        rep.mode = 'v3'; rep.hops = [rx3.id]; rep.internet = true; rep.dst = d2.id;
        rep.tx_nodes = [tx3.id]; rep.dst_node = tx3.id;
        if (tx3.id === rx3.id) { rep.internet = false; rep.tx_nodes = []; rep.dst_node = null; }
      }
      // qualita' inventata per tratto: radio = RSSI/SNR dalla distanza; Internet = datagrammi persi
      rep.q = {};
      Core.buildLinks(rep).forEach(function (l) {
        var a = byId[l.from], b = byId[l.to];
        if (!a || !b) return;
        if (l.medium === 'radio') {
          var d = Core.distKm(a, b);
          rep.q[l.from + '>' + l.to] = { rssi: Math.round(-72 - d * 1.3 - rand() * 6), snr: Math.round(9 - d * 0.25 + (rand() - 0.5) * 4) };
        } else {
          var total = 60 + Math.floor(rand() * 60);
          rep.q[l.from + '>' + l.to] = { lost: rand() < 0.7 ? 0 : 1 + Math.floor(rand() * 3), total: total };
        }
      });
      return rep;
    }

    function step(dtMs) {
      clock += dtMs;
      mobiles.forEach(function (m) {            // deriva lenta, solo per i mobili con GPS
        if (m.pos !== 'GPS') return;
        m.lat += (rand() - 0.5) * 0.0016; m.lon += (rand() - 0.5) * 0.0020;
      });
      var started = [];
      next -= dtMs;
      if (next <= 0) { started.push(makeReport()); next = 1800 + Math.floor(rand() * 5000); }
      return { started: started };
    }

    return { stations: list, step: step };
  }

  var api = { create: create, stations: stations };
  if (typeof module !== 'undefined' && module.exports) module.exports = api; else root.MappaSim = api;
})(typeof window !== 'undefined' ? window : this);
