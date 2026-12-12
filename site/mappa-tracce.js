// Tracce delle stazioni sulla mappa (12/12/2026, come aprs.fi): per ogni stazione i punti ricevuti, uniti da rette, tenuti per un po' di tempo e poi fatti sfumare.
// Solo logica, senza mappa: la disegna mappa-app.js. Decisioni dell'autore: la mia traccia e quelle delle stazioni sentite; 1 ora di base (15 minuti, 1 ora, 6 ore, sempre);
// restano nel telefono (localStorage), mai su un server; una retta fra i punti e un cerchietto per punto con nominativo e ora.
(function (root) {
  'use strict';
  var MIN_MOVE_M = 10;            // un punto nuovo a meno di 10 m dall'ultimo non si aggiunge (da fermi non si riempie la mappa)...
  var MIN_GAP_MS = 60000;         // ...salvo che sia passato un minuto (il punto con l'ora nuova mostra che la stazione c'e' ancora)
  var MAX_POINTS = 400;           // per stazione
  var MAX_CALLS = 40;             // stazioni tracciate

  function distM(a, b) {
    var R = 6371000, r = Math.PI / 180, dLa = (b.lat - a.lat) * r, dLo = (b.lon - a.lon) * r;
    var h = Math.sin(dLa / 2) * Math.sin(dLa / 2) + Math.cos(a.lat * r) * Math.cos(b.lat * r) * Math.sin(dLo / 2) * Math.sin(dLo / 2);
    return 2 * R * Math.asin(Math.min(1, Math.sqrt(h)));
  }

  function create(opts) {
    opts = opts || {};
    var windowMs = opts.windowMs === undefined ? 3600000 : opts.windowMs;       // 0 = sempre
    var tracks = {};                                                            // CALL -> [{ lat, lon, t }]

    function validPt(p) { return p && typeof p.lat === 'number' && typeof p.lon === 'number' && isFinite(p.lat) && isFinite(p.lon) && Math.abs(p.lat) <= 90 && Math.abs(p.lon) <= 180 && typeof p.t === 'number' && isFinite(p.t); }

    return {
      // true se il punto e' stato aggiunto
      add: function (call, lat, lon, t) {
        call = String(call || '').trim().toUpperCase();
        var p = { lat: lat, lon: lon, t: t };
        if (!call || call.length > 12 || !validPt(p)) return false;
        var a = tracks[call];
        if (!a) {
          if (Object.keys(tracks).length >= MAX_CALLS) return false;
          a = tracks[call] = [];
        }
        var last = a[a.length - 1];
        if (last && t < last.t) return false;                                   // fuori ordine: si scarta
        if (last && distM(last, p) < MIN_MOVE_M && t - last.t < MIN_GAP_MS) return false;
        a.push(p);
        if (a.length > MAX_POINTS) a.splice(0, a.length - MAX_POINTS);
        return true;
      },
      setWindow: function (ms) { windowMs = ms; },
      getWindow: function () { return windowMs; },
      // i punti nella finestra: { CALL: [punti] }; chi non ha punti non compare
      visible: function (now) {
        var out = {};
        Object.keys(tracks).forEach(function (c) {
          var pts = windowMs > 0 ? tracks[c].filter(function (p) { return now - p.t <= windowMs; }) : tracks[c].slice();
          if (pts.length) out[c] = pts;
        });
        return out;
      },
      // toglie i punti piu' vecchi di quanto serve (con «sempre» non toglie nulla)
      prune: function (now) {
        if (windowMs <= 0) return;
        Object.keys(tracks).forEach(function (c) {
          tracks[c] = tracks[c].filter(function (p) { return now - p.t <= windowMs; });
          if (!tracks[c].length) delete tracks[c];
        });
      },
      clear: function () { tracks = {}; },
      count: function () { var n = 0; Object.keys(tracks).forEach(function (c) { n += tracks[c].length; }); return n; },
      toJSON: function () { return { formato: 'vl-tracce-1', tracce: tracks }; },
      // carica da un testo salvato: si controlla tutto (un dato rovinato non deve rompere la mappa)
      load: function (txt) {
        var o; try { o = typeof txt === 'string' ? JSON.parse(txt) : txt; } catch (e) { return 0; }
        if (!o || o.formato !== 'vl-tracce-1' || !o.tracce || typeof o.tracce !== 'object') return 0;
        var n = 0, self = this;
        Object.keys(o.tracce).slice(0, MAX_CALLS).forEach(function (c) {
          var a = o.tracce[c]; if (!Array.isArray(a)) return;
          a.slice(-MAX_POINTS).forEach(function (p) { if (p && self.add(c, p.lat, p.lon, p.t)) n++; });
        });
        return n;
      }
    };
  }

  var api = { create: create, distM: distM, MIN_MOVE_M: MIN_MOVE_M, MIN_GAP_MS: MIN_GAP_MS, MAX_POINTS: MAX_POINTS };
  if (typeof module !== 'undefined' && module.exports) module.exports = api; else root.MappaTracce = api;
})(typeof window !== 'undefined' ? window : this);
