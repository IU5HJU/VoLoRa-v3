// Tessere della mappa senza Internet (docs/mappa-interattiva.md §15): pacchetto MBTiles letto nel telefono con sql.js (incluso nel repository).
// Il file si tiene in memoria (circa 150 MB al massimo, vedi tools/tessere_zona.py) e si ricorda in IndexedDB.
(function (root) {
  'use strict';

  var sqlPromise = null;
  function sql() {
    if (!sqlPromise) sqlPromise = root.initSqlJs({ locateFile: function (f) { return 'vendor/sqljs/' + f; } });
    return sqlPromise;
  }

  // Apre un MBTiles (ArrayBuffer): ritorna { meta, bounds:[o,s,e,n], minzoom, maxzoom, bytes, tile(z,x,y) -> Uint8Array|null } con y in schema XYZ (come Leaflet).
  function open(buf) {
    return sql().then(function (SQL) {
      var db = new SQL.Database(new Uint8Array(buf)), meta = {};
      var m = db.exec('SELECT name, value FROM metadata');
      if (m.length) m[0].values.forEach(function (r) { meta[r[0]] = r[1]; });
      var chk = db.exec('SELECT COUNT(*) FROM tiles');            // errore se non e' un MBTiles
      if (!chk.length || !chk[0].values[0][0]) throw new Error('nessuna tessera nel pacchetto');
      var b = (meta.bounds || '').split(',').map(Number);
      var stmt = db.prepare('SELECT tile_data FROM tiles WHERE zoom_level = ? AND tile_column = ? AND tile_row = ?');
      return {
        meta: meta, bytes: buf.byteLength, count: chk[0].values[0][0],
        bounds: b.length === 4 && b.every(isFinite) ? b : null,
        minzoom: Number(meta.minzoom || 0), maxzoom: Number(meta.maxzoom || 18),
        tile: function (z, x, y) {
          stmt.bind([z, x, Math.pow(2, z) - 1 - y]);
          var out = stmt.step() ? stmt.get()[0] : null;
          stmt.reset();
          return out;
        }
      };
    });
  }

  // Livello Leaflet che disegna le tessere del pacchetto; fuori dal riquadro o dagli zoom del pacchetto resta vuoto.
  function layer(L, pack) {
    var mime = /jp/i.test(pack.meta.format || '') ? 'image/jpeg' : 'image/png';
    var G = L.GridLayer.extend({
      createTile: function (c, done) {
        var img = document.createElement('img'); img.alt = '';
        var data = pack.tile(c.z, c.x, c.y);
        if (!data) { setTimeout(function () { done(null, img); }, 0); return img; }
        var url = URL.createObjectURL(new Blob([data], { type: mime }));
        img.onload = function () { URL.revokeObjectURL(url); done(null, img); };
        img.onerror = function () { URL.revokeObjectURL(url); done(null, img); };
        img.src = url;
        return img;
      }
    });
    return new G({ minZoom: pack.minzoom, maxZoom: Math.max(pack.maxzoom, 18), maxNativeZoom: pack.maxzoom, attribution: pack.meta.attribution || '© OpenStreetMap contributors' });
  }

  // Memoria del telefono (IndexedDB): un solo pacchetto, quello caricato per ultimo.
  function idb() {
    return new Promise(function (ok, ko) {
      var r = root.indexedDB.open('volora-mappa', 1);
      r.onupgradeneeded = function () { r.result.createObjectStore('pacchetto'); };
      r.onsuccess = function () { ok(r.result); }; r.onerror = function () { ko(r.error); };
    });
  }
  function put(name, buf) { return idb().then(function (db) { return new Promise(function (ok, ko) { var t = db.transaction('pacchetto', 'readwrite'); t.objectStore('pacchetto').put({ name: name, buf: buf }, 'ultimo'); t.oncomplete = ok; t.onerror = function () { ko(t.error); }; }); }); }
  function get() { return idb().then(function (db) { return new Promise(function (ok, ko) { var q = db.transaction('pacchetto').objectStore('pacchetto').get('ultimo'); q.onsuccess = function () { ok(q.result || null); }; q.onerror = function () { ko(q.error); }; }); }); }
  function del() { return idb().then(function (db) { return new Promise(function (ok, ko) { var t = db.transaction('pacchetto', 'readwrite'); t.objectStore('pacchetto').delete('ultimo'); t.oncomplete = ok; t.onerror = function () { ko(t.error); }; }); }); }

  root.MappaTiles = { open: open, layer: layer, save: put, load: get, remove: del };
})(typeof window !== 'undefined' ? window : this);
