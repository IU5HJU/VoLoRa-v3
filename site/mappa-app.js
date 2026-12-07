// Mappa dentro l'app del telefono (docs/mappa-interattiva.md §10): segue l'invio o la ricezione di un oggetto
// con i dati che la scheda gia' manda via Bluetooth (E_PHASE, E_PROGRESS, E_DONE, E_RX, E_PEER).
// Nessuna animazione continua (l'app tiene lo schermo acceso durante l'invio); lo zoom segue i partecipanti
// finche' l'utente non muove la mappa, poi resta fermo fino a «Ricentra».
(function (root) {
  'use strict';
  var Core = root.MappaCore;

  // Partecipanti: { me, peer, nodes[] } -> punti {lat, lon} per l'inquadratura.
  function participantPoints(p) {
    var pts = [];
    if (p.me) pts.push(p.me);
    if (p.peer) pts.push(p.peer);
    (p.nodes || []).forEach(function (n) { pts.push(n); });
    return pts;
  }

  // Riquadro che contiene tutti i punti, con un margine minimo se ce n'e' uno solo o sono molto vicini.
  function boundsFor(pts, minSpanDeg) {
    if (!pts.length) return null;
    var la0 = 90, la1 = -90, lo0 = 180, lo1 = -180;
    pts.forEach(function (q) { la0 = Math.min(la0, q.lat); la1 = Math.max(la1, q.lat); lo0 = Math.min(lo0, q.lon); lo1 = Math.max(lo1, q.lon); });
    var m = minSpanDeg || 0.01;
    if (la1 - la0 < m) { var c = (la0 + la1) / 2; la0 = c - m / 2; la1 = c + m / 2; }
    if (lo1 - lo0 < m) { var d = (lo0 + lo1) / 2; lo0 = d - m / 2; lo1 = d + m / 2; }
    return [[la0, lo0], [la1, lo1]];
  }

  function create(el, opts) {
    opts = opts || {};
    var L = root.L, map = null, layers = null;
    var P = { me: null, peer: null, nodes: [] }, rubrica = [];
    var moved = false, state = 'idle', phaseText = '', online = null, offlineLayer = null, usingPack = false;

    function ensure() {
      if (map || !L) return !!map;
      map = L.map(el, { zoomControl: true, attributionControl: true, zoomAnimation: false, fadeAnimation: false, markerZoomAnimation: false });
      online = L.tileLayer(opts.tiles || 'https://tile.openstreetmap.org/{z}/{x}/{y}.png', { maxZoom: 18, attribution: '© OpenStreetMap' }).addTo(map);
      layers = L.layerGroup().addTo(map);
      ['pointerdown', 'wheel', 'touchstart'].forEach(function (t) { el.addEventListener(t, function () { moved = true; }, { passive: true }); });
      map.setView([42.5, 12.5], 5);
      return true;
    }

    function marker(pt, label, cls) {
      return L.marker([pt.lat, pt.lon], { icon: L.divIcon({ className: '', html: '<span class="mk ' + cls + '">' + label + '</span>', iconSize: [0, 0] }) });
    }

    function draw() {
      if (!ensure()) return;
      layers.clearLayers();
      var shown = {};   // la rubrica della zona: nodi tratteggiati, fuori dall'inquadratura (non spostano lo zoom)
      [P.peer].concat(P.nodes).forEach(function (q) { if (q && q.call) shown[q.call.toUpperCase()] = 1; });
      rubrica.forEach(function (n) { if (!shown[n.call]) marker(n, n.call, 'rub').addTo(layers); });
      var active = state === 'sending' || state === 'receiving';
      var line = [];
      if (P.me) { marker(P.me, 'io', active ? 'tx' : 'idle').addTo(layers); }
      if (P.peer) { marker(P.peer, P.peer.call || '?', active ? 'rx' : 'idle').addTo(layers); }
      P.nodes.forEach(function (n) { marker(n, n.call || 'nodo', 'hop').addTo(layers); });
      var a = state === 'receiving' ? P.peer : P.me, b = state === 'receiving' ? P.me : P.peer;
      var chain = [a].concat(P.nodes).concat([b]).filter(Boolean);
      chain.forEach(function (q) { line.push([q.lat, q.lon]); });
      if (line.length > 1) L.polyline(line, { color: active ? '#d9534f' : '#888', weight: 4, dashArray: active ? null : '6 6' }).addTo(layers);
    }

    function fit(force) {
      if (!ensure()) return;
      if (moved && !force) return;
      var b = boundsFor(participantPoints(P), 0.01);
      if (!b) return;
      map.invalidateSize();
      var w = el.clientWidth, h = el.clientHeight;
      if (!w || !h) return;                       // sezione nascosta: si ripete quando compare
      map.fitBounds(b, { animate: false, padding: [28, 28], maxZoom: 15 });
      if (force) moved = false;
    }

    return {
      participants: P,
      // sfondo: il pacchetto scaricato (senza Internet) al posto delle tessere di OpenStreetMap; null = di nuovo online
      setPackLayer: function (lay) { ensure(); if (offlineLayer) map.removeLayer(offlineLayer); offlineLayer = lay; if (lay) { if (online) map.removeLayer(online); lay.addTo(map); usingPack = true; } else { if (online && !map.hasLayer(online)) online.addTo(map); usingPack = false; } },
      usingPack: function () { return usingPack; },
      setRubrica: function (list) { rubrica = list || []; draw(); },
      setState: function (s) { state = s; draw(); fit(false); },
      getState: function () { return state; },
      setMe: function (pt) { P.me = pt; draw(); fit(false); },
      setPeer: function (pt) { P.peer = pt; draw(); fit(false); },
      addNode: function (pt) { P.nodes = P.nodes.filter(function (n) { return n.call !== pt.call; }).concat([pt]); draw(); fit(false); },
      reset: function () { P.peer = null; P.nodes = []; moved = false; state = 'idle'; draw(); },
      recenter: function () { fit(true); },
      showBounds: function (b) { ensure(); if (map && !moved && el.clientWidth) map.fitBounds(b, { animate: false }); },
      shown: function () { ensure(); if (map) map.invalidateSize(); fit(false); },
      hasMoved: function () { return moved; },
      map: function () { return map; }
    };
  }

  var api = { create: create, boundsFor: boundsFor, participantPoints: participantPoints };
  if (typeof module !== 'undefined' && module.exports) module.exports = api; else root.MappaApp = api;
})(typeof window !== 'undefined' ? window : this);
