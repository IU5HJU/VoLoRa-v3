// Mappa di zona SENZA Internet (25/12/2026): un pacchetto MBTiles (tessere OpenStreetMap di una zona, fatto sul PC con tools/tessere_zona.py, vedi docs/mappa-pacchetto-zona.md)
// si carica dal telefono e si legge con sql.js (incluso in web/vendor/sqljs, nessuna rete). Un solo pacchetto, quello caricato per ultimo, ricordato in IndexedDB.
// Derivato da site/mappa-tiles.js (senza Leaflet: la mappa dell'app disegna le tessere da se').
(function (root) {
  'use strict';
  var sqlPromise = null;
  function sql() { if (!sqlPromise) sqlPromise = root.initSqlJs({ locateFile: function (f) { return 'vendor/sqljs/' + f; } }); return sqlPromise; }

  // Apre un MBTiles (ArrayBuffer): { meta, name, bytes, count, bounds:[o,s,e,n]|null, minzoom, maxzoom, mime, tile(z,x,y) -> Uint8Array|null } con y in schema XYZ.
  function open(buf) {
    return sql().then(function (SQL) {
      var db = new SQL.Database(new Uint8Array(buf)), meta = {};
      var m = db.exec('SELECT name, value FROM metadata');
      if (m.length) m[0].values.forEach(function (r) { meta[r[0]] = r[1]; });
      var chk = db.exec('SELECT COUNT(*) FROM tiles');
      if (!chk.length || !chk[0].values[0][0]) throw new Error('nessuna tessera nel pacchetto');
      var b = (meta.bounds || '').split(',').map(Number);
      var stmt = db.prepare('SELECT tile_data FROM tiles WHERE zoom_level = ? AND tile_column = ? AND tile_row = ?');
      return {
        meta: meta, name: meta.name || 'zona', bytes: buf.byteLength, count: chk[0].values[0][0],
        bounds: b.length === 4 && b.every(isFinite) ? b : null,
        minzoom: Number(meta.minzoom || 0), maxzoom: Number(meta.maxzoom || 18),
        mime: /jp/i.test(meta.format || '') ? 'image/jpeg' : 'image/png',
        tile: function (z, x, y) { stmt.bind([z, x, Math.pow(2, z) - 1 - y]); var out = stmt.step() ? stmt.get()[0] : null; stmt.reset(); return out; }
      };
    });
  }
  function idb() {
    return new Promise(function (ok, ko) {
      var r = root.indexedDB.open('volora-chat-mappa', 1);
      r.onupgradeneeded = function () { r.result.createObjectStore('pacchetto'); };
      r.onsuccess = function () { ok(r.result); }; r.onerror = function () { ko(r.error); };
    });
  }
  function put(name, buf) { return idb().then(function (db) { return new Promise(function (ok, ko) { var t = db.transaction('pacchetto', 'readwrite'); t.objectStore('pacchetto').put({ name: name, buf: buf }, 'ultimo'); t.oncomplete = ok; t.onerror = function () { ko(t.error); }; }); }); }
  function get() { return idb().then(function (db) { return new Promise(function (ok, ko) { var q = db.transaction('pacchetto').objectStore('pacchetto').get('ultimo'); q.onsuccess = function () { ok(q.result || null); }; q.onerror = function () { ko(q.error); }; }); }); }
  function del() { return idb().then(function (db) { return new Promise(function (ok, ko) { var t = db.transaction('pacchetto', 'readwrite'); t.objectStore('pacchetto').delete('ultimo'); t.oncomplete = ok; t.onerror = function () { ko(t.error); }; }); }); }
  root.VLZONA = { open: open, save: put, load: get, remove: del };
})(typeof window !== 'undefined' ? window : this);
