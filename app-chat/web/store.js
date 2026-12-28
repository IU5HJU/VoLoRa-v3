// VoLoRa Chat: MEMORIA DEI MESSAGGI sul telefono (decisioni del 21/12/2026, docs/app-chat-v3.md §3c). Tutto resta sul telefono finche' l'utente non lo cancella; si puo' esportare e importare a file.
// Funziona SENZA Internet (regola ferma di CLAUDE.md): solo IndexedDB del dispositivo, nessuna rete.
// E' uno STRATO: le schermate usano soltanto queste funzioni (aperte con VLStore.open()), cosi' l'archivio si puo' sostituire (per esempio con uno nativo, se la ricezione in sfondo lo richiede) senza cambiare le schermate.
//
// Messaggio: { id, chat, dir:'in'|'out', kind:'voice'|'text'|'image'|'file', ts, from, to, state, read, dur, name, mime, size, crc, meta:{rung,rssi,snr,distKm,via,levels:{got,total}}, text }
//   state: queued, sending, sent, delivered, failed, interrupted (era in invio quando l'app e' stata chiusa), received, partial
//   il contenuto (byte del vocale, immagine, file) sta a parte, per id: put/get con ArrayBuffer.
(function (root) {
  'use strict';
  var R = (typeof module !== 'undefined' && module.exports) ? require('./routing.js') : root.VLRouting;
  var DB_NAME = 'volora-chat', DB_VER = 1;
  var DEDUPE_WINDOW_MS = 10 * 60 * 1000;      // lo stesso oggetto (mittente + CRC32 + dimensione) entro 10 minuti e' lo stesso messaggio (da confermare con l'autore)

  function reqP(r) { return new Promise(function (ok, ko) { r.onsuccess = function () { ok(r.result); }; r.onerror = function () { ko(r.error); }; }); }
  function txP(db, stores, mode, fn) {
    return new Promise(function (ok, ko) {
      var t = db.transaction(stores, mode), out;
      try { out = fn(t); } catch (e) { try { t.abort(); } catch (x) { /* gia' chiusa */ } ko(e); return; }
      var outP = Promise.resolve(out);
      outP.catch(function (e) { try { t.abort(); } catch (x) { /* gia' chiusa */ } ko(e); });        // un errore dentro la transazione la annulla e arriva a chi ha chiamato
      t.oncomplete = function () { outP.then(ok, ko); };
      t.onerror = function () { ko(t.error); };
      t.onabort = function () { ko(t.error || new Error('transazione annullata')); };
    });
  }
  function toAB(d) {
    if (d == null) return null;
    if (d instanceof ArrayBuffer) return d.slice(0);
    if (ArrayBuffer.isView(d)) return d.buffer.slice(d.byteOffset, d.byteOffset + d.byteLength);
    throw new Error('contenuto non valido (ArrayBuffer o Uint8Array)');
  }
  var B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  function b64enc(ab) {
    var u = new Uint8Array(ab), o = '', i;
    for (i = 0; i + 2 < u.length; i += 3) { var v = (u[i] << 16) | (u[i + 1] << 8) | u[i + 2]; o += B64[v >> 18 & 63] + B64[v >> 12 & 63] + B64[v >> 6 & 63] + B64[v & 63]; }
    if (u.length - i === 1) { var a = u[i] << 16; o += B64[a >> 18 & 63] + B64[a >> 12 & 63] + '=='; }
    else if (u.length - i === 2) { var b = (u[i] << 16) | (u[i + 1] << 8); o += B64[b >> 18 & 63] + B64[b >> 12 & 63] + B64[b >> 6 & 63] + '='; }
    return o;
  }
  function b64dec(s) {
    var m = {}, i; for (i = 0; i < 64; i++) m[B64[i]] = i;
    var pad = s.endsWith('==') ? 2 : s.endsWith('=') ? 1 : 0, n = s.length / 4 * 3 - pad, u = new Uint8Array(n), p = 0;
    for (i = 0; i < s.length; i += 4) {
      var v = (m[s[i]] << 18) | (m[s[i + 1]] << 12) | ((m[s[i + 2]] || 0) << 6) | (m[s[i + 3]] || 0);
      if (p < n) u[p++] = v >> 16 & 255; if (p < n) u[p++] = v >> 8 & 255; if (p < n) u[p++] = v & 255;
    }
    return u.buffer;
  }

  function open(opts) {
    opts = opts || {};
    var idb = opts.indexedDB || (typeof indexedDB !== 'undefined' ? indexedDB : null);
    if (!idb) return Promise.reject(new Error('IndexedDB non disponibile'));
    var name = opts.name || DB_NAME;
    return new Promise(function (ok, ko) {
      var rq = idb.open(name, DB_VER);
      rq.onupgradeneeded = function () {
        var db = rq.result;
        var ch = db.createObjectStore('chats', { keyPath: 'id' }); ch.createIndex('lastTs', 'lastTs');
        var ms = db.createObjectStore('messages', { keyPath: 'id', autoIncrement: true });
        ms.createIndex('chatTs', ['chat', 'ts']); ms.createIndex('dk', 'dk'); ms.createIndex('ek', 'ek');
        db.createObjectStore('blobs');
        db.createObjectStore('meta');
      };
      rq.onerror = function () { ko(rq.error); };
      rq.onsuccess = function () { var db = rq.result; recover(db).then(function () { ok(makeStore(db, opts)); }, ko); };
    });
  }
  // all'apertura: cio' che era «in invio» quando l'app si e' chiusa diventa «interrotto» (si potra' riprovare)
  function recover(db) {
    return txP(db, ['messages'], 'readwrite', function (t) {
      var st = t.objectStore('messages'), c = st.openCursor();
      c.onsuccess = function () { var cur = c.result; if (!cur) return; if (cur.value.state === 'sending') { var v = cur.value; v.state = 'interrupted'; cur.update(v); } cur.continue(); };
    });
  }

  function makeStore(db, opts) {
    var clock = opts.now || function () { return Date.now(); };
    var S = {};
    S.close = function () { db.close(); };
    S.persist = function () { try { return (typeof navigator !== 'undefined' && navigator.storage && navigator.storage.persist) ? navigator.storage.persist() : Promise.resolve(false); } catch (e) { return Promise.resolve(false); } };

    function preview(m) { return !m ? '' : m.kind === 'text' ? (m.text || '') : m.kind === 'voice' ? '\ud83c\udfa4 ' + fmtDur(m.dur) : m.kind === 'image' ? '\ud83d\uddbc immagine' : '\ud83d\udcc4 ' + (m.name || 'file'); }
    function fmtDur(s) { s = Math.round(s || 0); return Math.floor(s / 60) + ':' + ('0' + (s % 60)).slice(-2); }
    S.preview = preview;

    // Aggiunge un messaggio. data (ArrayBuffer/Uint8Array) e' il contenuto. Ritorna {id, dup, chat}.
    S.addMessage = function (m, data) {
      var rec = Object.assign({ dir: 'out', kind: 'text', state: 'queued', meta: {} }, m);
      rec.ts = rec.ts || clock();
      rec.from = R.norm(rec.from); rec.to = R.norm(rec.to);
      rec.chat = rec.chat || R.chatKey(rec.dir, rec.from, rec.to);
      var ab = toAB(data); if (ab) rec.size = ab.byteLength;
      if (rec.dir === 'in') { rec.read = false; if (rec.state === 'queued') rec.state = 'received'; if (rec.crc != null) rec.dk = R.dedupeKey(rec.from, rec.crc, rec.size || 0); }
      else rec.read = true;
      rec.ek = [rec.chat, rec.dir, rec.ts, rec.from, rec.kind, rec.crc == null ? '' : rec.crc, (rec.text || '').length, rec.name || ''].join('|');      // identifica il messaggio nelle importazioni: non dipende dalla dimensione, che puo' cambiare (immagine che si affina)
      return txP(db, ['chats', 'messages', 'blobs'], 'readwrite', function (t) {
        var chats = t.objectStore('chats'), msgs = t.objectStore('messages'), blobs = t.objectStore('blobs');
        return new Promise(function (resolve, reject) {
          function insert() {
            var ra = msgs.add(rec);
            ra.onsuccess = function () {
              var id = ra.result;
              if (ab) blobs.put(ab, id);
              var cg = chats.get(rec.chat);
              cg.onsuccess = function () {
                var c = cg.result || { id: rec.chat, name: R.chatName(rec.chat), kind: R.chatKind(rec.chat), unread: 0, lastTs: 0 };
                if (rec.ts >= c.lastTs) { c.lastTs = rec.ts; c.lastMsgId = id; }
                if (rec.dir === 'in') c.unread = (c.unread || 0) + 1;
                chats.put(c);
                resolve({ id: id, dup: false, chat: rec.chat });
              };
            };
          }
          if (rec.dk) {
            var q = msgs.index('dk').getAll(rec.dk);
            q.onsuccess = function () {
              var same = (q.result || []).filter(function (x) { return Math.abs(x.ts - rec.ts) <= DEDUPE_WINDOW_MS; })[0];
              if (same) resolve({ id: same.id, dup: true, chat: same.chat }); else insert();
            };
          } else insert();
          t.onabort = function () { reject(t.error); };
        });
      }).then(function (r) { return r; });
    };
    S.updateMessage = function (id, patch) {
      return txP(db, ['messages'], 'readwrite', function (t) {
        var st = t.objectStore('messages'), g = st.get(id);
        return new Promise(function (resolve, reject) {
          g.onsuccess = function () { var v = g.result; if (!v) { reject(new Error('messaggio inesistente: ' + id)); return; } if (patch.meta) patch = Object.assign({}, patch, { meta: Object.assign({}, v.meta, patch.meta) }); var n = Object.assign(v, patch); st.put(n); resolve(n); };
        });
      });
    };
    S.findByDk = function (dk) { return txP(db, ['messages'], 'readonly', function (t) { return reqP(t.objectStore('messages').index('dk').getAll(dk)); }); };       // i messaggi con quella chiave di deduplica (mittente|crc|dimensione)
    S.getMessage = function (id) { return txP(db, ['messages'], 'readonly', function (t) { return reqP(t.objectStore('messages').get(id)); }); };
    S.getData = function (id) { return txP(db, ['blobs'], 'readonly', function (t) { return reqP(t.objectStore('blobs').get(id)); }); };
    // aggiorna il contenuto (per esempio un'immagine che si affina)
    S.putData = function (id, data) { var ab = toAB(data); return txP(db, ['blobs', 'messages'], 'readwrite', function (t) { t.objectStore('blobs').put(ab, id); var g = t.objectStore('messages').get(id); g.onsuccess = function () { if (g.result) { g.result.size = ab.byteLength; t.objectStore('messages').put(g.result); } }; }); };
    S.listMessages = function (chat, o) {
      o = o || {};
      return txP(db, ['messages'], 'readonly', function (t) {
        var rng = IDBKeyRange.bound([chat, o.after != null ? o.after : -Infinity], [chat, o.before != null ? o.before : Infinity]);
        return reqP(t.objectStore('messages').index('chatTs').getAll(rng, o.limit || undefined));
      }).then(function (all) { return all.sort(function (a, b) { return a.ts - b.ts || a.id - b.id; }); });
    };
    // tutte le immagini e i file di tutte le chat (CQ, dirette, nodi), dal piu' recente (scheda «File e immagini»)
    S.listMedia = function () {
      return txP(db, ['messages'], 'readonly', function (t) { return reqP(t.objectStore('messages').getAll()); }).then(function (all) {
        return all.filter(function (m) { return (m.kind === 'image' || m.kind === 'file') && m.state !== 'queued' && m.state !== 'sending'; }).sort(function (a, b) { return b.ts - a.ts || b.id - a.id; });
      });
    };
    S.listChats = function () {
      return txP(db, ['chats', 'messages'], 'readonly', function (t) {
        return reqP(t.objectStore('chats').getAll()).then(function (cs) {
          return Promise.all(cs.map(function (c) {
            return (c.lastMsgId != null ? reqP(t.objectStore('messages').get(c.lastMsgId)) : Promise.resolve(null)).then(function (m) { return Object.assign({}, c, { last: m || null, preview: preview(m) }); });
          }));
        });
      }).then(function (cs) { return cs.sort(function (a, b) { return b.lastTs - a.lastTs; }); });
    };
    // crea una chat vuota (per esempio «nuova chat» con un nominativo)
    S.ensureChat = function (key) {
      key = R.norm(key);
      return txP(db, ['chats'], 'readwrite', function (t) { var st = t.objectStore('chats'), g = st.get(key); g.onsuccess = function () { if (!g.result) st.put({ id: key, name: R.chatName(key), kind: R.chatKind(key), unread: 0, lastTs: 0 }); }; }).then(function () { return key; });
    };
    S.markRead = function (chat) {
      return txP(db, ['chats', 'messages'], 'readwrite', function (t) {
        var chats = t.objectStore('chats'), g = chats.get(chat);
        g.onsuccess = function () { if (g.result) { g.result.unread = 0; chats.put(g.result); } };
        var c = t.objectStore('messages').index('chatTs').openCursor(IDBKeyRange.bound([chat, -Infinity], [chat, Infinity]));
        c.onsuccess = function () { var cur = c.result; if (!cur) return; if (cur.value.dir === 'in' && !cur.value.read) { var v = cur.value; v.read = true; cur.update(v); } cur.continue(); };
      });
    };
    S.setDraft = function (chat, text) { return txP(db, ['meta'], 'readwrite', function (t) { var st = t.objectStore('meta'); if (text) st.put(text, 'draft:' + chat); else st.delete('draft:' + chat); }); };
    S.getDraft = function (chat) { return txP(db, ['meta'], 'readonly', function (t) { return reqP(t.objectStore('meta').get('draft:' + chat)).then(function (v) { return v || ''; }); }); };

    function recalcChat(t, chat) {   // dopo una cancellazione: ultimo messaggio e non letti della chat
      return new Promise(function (resolve) {
        var chats = t.objectStore('chats'), c = t.objectStore('messages').index('chatTs').getAll(IDBKeyRange.bound([chat, -Infinity], [chat, Infinity]));
        c.onsuccess = function () {
          var all = c.result.sort(function (a, b) { return a.ts - b.ts || a.id - b.id; }), g = chats.get(chat);
          g.onsuccess = function () {
            if (g.result) { var last = all[all.length - 1]; g.result.lastTs = last ? last.ts : 0; g.result.lastMsgId = last ? last.id : undefined; g.result.unread = all.filter(function (x) { return x.dir === 'in' && !x.read; }).length; chats.put(g.result); }
            resolve();
          };
        };
      });
    }
    S.deleteMessage = function (id) {
      return txP(db, ['chats', 'messages', 'blobs'], 'readwrite', function (t) {
        var g = t.objectStore('messages').get(id);
        g.onsuccess = function () { var m = g.result; if (!m) return; t.objectStore('messages').delete(id); t.objectStore('blobs').delete(id); recalcChat(t, m.chat); };
      });
    };
    S.deleteChat = function (chat) {
      return txP(db, ['chats', 'messages', 'blobs', 'meta'], 'readwrite', function (t) {
        var c = t.objectStore('messages').index('chatTs').openCursor(IDBKeyRange.bound([chat, -Infinity], [chat, Infinity]));
        c.onsuccess = function () { var cur = c.result; if (!cur) return; t.objectStore('blobs').delete(cur.value.id); cur.delete(); cur.continue(); };
        t.objectStore('chats').delete(chat); t.objectStore('meta').delete('draft:' + chat);
      });
    };
    S.deleteAll = function () { return txP(db, ['chats', 'messages', 'blobs', 'meta'], 'readwrite', function (t) { ['chats', 'messages', 'blobs', 'meta'].forEach(function (n) { t.objectStore(n).clear(); }); }); };
    // «memoria: N messaggi, X MB»
    S.usage = function () {
      return txP(db, ['messages'], 'readonly', function (t) { return reqP(t.objectStore('messages').getAll()); })
        .then(function (all) { return { messages: all.length, bytes: all.reduce(function (s, m) { return s + (m.size || 0); }, 0) }; });
    };

    // ESPORTAZIONE e IMPORTAZIONE a file (testo JSON con i contenuti in base64): funziona anche senza Internet.
    S.exportAll = function () {
      return txP(db, ['chats', 'messages', 'blobs'], 'readonly', function (t) {
        return Promise.all([reqP(t.objectStore('chats').getAll()), reqP(t.objectStore('messages').getAll()), reqP(t.objectStore('blobs').getAllKeys())]).then(function (r) {
          var keys = {}; r[2].forEach(function (k) { keys[k] = true; });
          return Promise.all(r[1].map(function (m) { return keys[m.id] ? reqP(t.objectStore('blobs').get(m.id)).then(function (ab) { return Object.assign({}, m, { data: b64enc(ab) }); }) : Object.assign({}, m); })).then(function (ms) { return { chats: r[0], messages: ms }; });
        });
      }).then(function (x) {
        x.messages.forEach(function (m) { delete m.id; });
        return JSON.stringify({ format: 'vl-chat-export-1', created: clock(), chats: x.chats.map(function (c) { return { id: c.id, name: c.name, kind: c.kind }; }), messages: x.messages });
      });
    };
    // ritorna {added, skipped}: i messaggi gia' presenti (stessa chiave «ek») non si ripetono
    S.importAll = function (text) {
      var d; try { d = JSON.parse(text); } catch (e) { return Promise.reject(new Error('file non valido')); }
      if (!d || d.format !== 'vl-chat-export-1' || !Array.isArray(d.messages)) return Promise.reject(new Error('non e\' un\'esportazione di VoLoRa Chat'));
      var added = 0, skipped = 0, seq = Promise.resolve();
      d.messages.forEach(function (m) {
        seq = seq.then(function () {
          var data = m.data ? b64dec(m.data) : null; var rec = Object.assign({}, m); delete rec.data; delete rec.id;
          return txP(db, ['messages'], 'readonly', function (t) { return reqP(t.objectStore('messages').index('ek').getAll(rec.ek)); }).then(function (ex) {
            if (ex.length) { skipped++; return null; }
            return S.addMessage(Object.assign(rec, { _imp: true }), data).then(function (r) { if (r.dup) skipped++; else added++; });
          });
        });
      });
      return seq.then(function () { return { added: added, skipped: skipped }; });
    };
    return S;
  }

  var api = { open: open, DEDUPE_WINDOW_MS: DEDUPE_WINDOW_MS, b64enc: b64enc, b64dec: b64dec };
  if (typeof module !== 'undefined' && module.exports) module.exports = api; else root.VLStore = api;
})(typeof self !== 'undefined' ? self : this);
