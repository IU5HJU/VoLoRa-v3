// VoLoRa Chat: a quale CHAT appartiene un messaggio (decisioni del 21/12/2026, docs/app-chat-v3.md §3e). Funzioni pure, senza rete e senza memoria: si provano in Node (tests/test_store.js).
//  - messaggi a tutti (CQ) -> una sola chat «CQ»; con il nominativo di chi parla dentro la bolla;
//  - messaggi diretti -> la chat del MITTENTE; i messaggi che invio -> la chat del DESTINATARIO (o «CQ»);
//  - il nominativo e' quello esatto, in maiuscolo (IU5HJU/P e' una chat diversa da IU5HJU);
//  - i nodi (nominativo che finisce in /N) hanno il loro tipo di chat.
(function (root) {
  'use strict';
  var CQ = 'CQ';
  function norm(call) { return String(call == null ? '' : call).trim().toUpperCase(); }
  // dir: 'in' | 'out'; from, to: nominativi (to puo' essere «CQ» o vuoto = a tutti)
  function chatKey(dir, from, to) {
    var f = norm(from), t = norm(to);
    if (dir === 'out') return !t || t === CQ ? CQ : t;
    if (!t || t === CQ) return CQ;          // arrivato a tutti: una chat sola
    return f || CQ;                         // diretto a me: la chat del mittente (senza mittente noto, resta in CQ per non perderlo)
  }
  function chatKind(key) { return key === CQ ? 'cq' : /\/N$/.test(key) ? 'node' : 'peer'; }
  function chatName(key) { return key === CQ ? 'CQ \u00b7 tutti' : key; }
  // chiave per riconoscere lo stesso oggetto arrivato due volte (da un nodo e in diretta): mittente + CRC32 + dimensione, mai il numero locale
  function dedupeKey(from, crc, size) { return norm(from) + '|' + (crc >>> 0).toString(16) + '|' + (size >>> 0); }
  var api = { CQ: CQ, norm: norm, chatKey: chatKey, chatKind: chatKind, chatName: chatName, dedupeKey: dedupeKey };
  if (typeof module !== 'undefined' && module.exports) module.exports = api; else root.VLRouting = api;
})(typeof self !== 'undefined' ? self : this);
