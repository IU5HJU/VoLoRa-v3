// La scheda finta dei test delle pagine del telefono (Web Bluetooth simulato): un modello in JavaScript del ponte (tools/ble_bridge.py).
module.exports = `
(() => {
  const SERVICE = 'c49a1433-9f1b-4af8-9826-951953e47edb';
  const U = n => 'c49a143' + n + '-9f1b-4af8-9826-951953e47edb';
  const crcT = (() => { const t = new Uint32Array(256); for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; t[n] = c >>> 0; } return t; })();
  const crc32 = b => { let c = 0xFFFFFFFF; for (const x of b) c = crcT[(c ^ x) & 255] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; };
  const rd = (b, o, n) => { let v = 0; for (let i = 0; i < n; i++) v = v * 256 + b[o + i]; return v; };
  const w = (...a) => new Uint8Array(a.flat());
  const be = (v, n) => Array.from({ length: n }, (_, i) => (v >>> (8 * (n - 1 - i))) & 255);
  const BLOCK = 1024;
  const board = window.__board = { pos: false, call: 'IU5HJU', sess: null, done: [], log: [], dropAtBlock: -1, noPosition: false, writes: 0, maxWrite: 0, mtuLimit: 1e9, resumed: 0, dropped: false, posBytes: null, rx: null };
  const listeners = {};
  function mk(uuid) {
    const ch = { uuid, _l: [], properties: {} };
    ch.addEventListener = (t, f) => ch._l.push(f);
    ch.startNotifications = async () => ch;
    ch.notify = bytes => { const v = new DataView(new Uint8Array(bytes).buffer); for (const f of ch._l) f({ target: { value: v } }); };
    return ch;
  }
  const cmd = mk(U('4')), dataIn = mk(U('5')), evt = mk(U('6')), dataOut = mk(U('7'));
  const ev = (...a) => evt.notify(w(...a));
  board.ev = ev; board.be = be;
  const pull = k => { const s = board.sess; const off = k * BLOCK, len = Math.min(BLOCK, s.size - off); s.asked.add(k); ev(0x89, be(s.obj, 2), be(off, 3), be(len, 2)); };
  function prefetch() {
    const s = board.sess; if (!s || !board.connected) return;
    for (let k = s.idx; k < Math.min(s.idx + 3, s.n); k++) if (!s.cache.has(k) && !s.asked.has(k)) pull(k);
  }
  function radioStep() {
    const s = board.sess; if (!s) return;
    if (s.cache.has(s.idx)) {
      s.sent.set(s.idx, s.cache.get(s.idx)); s.cache.delete(s.idx); s.idx++;
      if (board.dropAtBlock === s.idx && !board.dropped) { board.dropped = true; board.drop(); return; }
      if (s.idx >= s.n) {
        const all = new Uint8Array(s.size); for (const [k, v] of s.sent) all.set(v, k * BLOCK);
        board.done.push({ obj: s.obj, kind: s.kind, lends: s.lends, data: all, crcOk: crc32(all) === s.crc, dest: s.dest, name: s.name, pos: board.posBytes });
        if (board.retry) { const rc = []; for (const c of board.retry) { rc.push(c.length); for (const ch of c) rc.push(ch.charCodeAt(0)); } ev(0x95, be(s.obj, 2), board.retry.length, rc); }
        ev(0x86, be(s.obj, 2), 0); board.sess = null; return;
      }
      if (s.idx % 2 === 0) ev(0x85, be(s.obj, 2), Math.floor(100 * s.idx / s.n), 5, be(10, 3));
      prefetch();
    }
    setTimeout(radioStep, 15);
  }
  cmd.writeValue = async v => {
    const b = new Uint8Array(v.buffer || v); board.log.push(b[0]);
    if (b[0] === 0x01) { const call = Array.from(board.call).map(c => c.charCodeAt(0)); evt.notify(w(0x80, 1, 0, be(0xFFF, 2), be(BLOCK, 3), be(65536, 3), board.pos ? 1 : 0, call.length, call)); }
    else if (b[0] === 0x02) { board.pos = true; board.posBytes = Array.from(b.slice(1)); }
    else if (b[0] === 0x30) { board.logReqs = (board.logReqs || 0) + 1; const t = new TextEncoder().encode(board.logText || 'riga uno\\nriga due\\n'); const half = Math.ceil(t.length / 2); evt.notify(w(0x8F, 0, 0, Array.from(t.slice(0, half)))); evt.notify(w(0x8F, 1, 1, Array.from(t.slice(half)))); }
    else if (b[0] === 0x32) {                           // C_CMD: un comando come sulla seriale; risposta E_CMD a pezzi da 100 byte
      const text = new TextDecoder().decode(b.slice(2, 2 + b[1]));
      board.cmds = (board.cmds || []); board.cmds.push(text);
      const cf = board.cfg = board.cfg || { call: Array.from(board.call || []).join('') || '-', freq: '433.475', power: 17, pmin: 2, pmax: 17, mode: 0, gps: 0, gpsok: 1, loc: '-', beacon: 0, tcxo: 0, gap: 0, vfreq: '433.475', vfreqd: '433.475', vshift: 0, vvol: 7, vmic: -50, vrete: 1 };
      let out = '';
      const m = /^(\\S+)\\s*(.*)$/.exec(text.trim()) || [];
      const cmd = (m[1] || '').toUpperCase(), arg = m[2] || '';
      if (board.noCmd) return;                          // firmware senza le impostazioni dall'app: nessuna risposta
      if (cmd === 'CFG') out = 'CFG call=' + cf.call + ' freq=' + cf.freq + ' power=' + cf.power + ' pmin=' + cf.pmin + ' pmax=' + cf.pmax + ' mode=' + cf.mode + ' gps=' + cf.gps + ' gpsok=' + cf.gpsok + ' loc=' + cf.loc + ' beacon=' + cf.beacon + ' tcxo=' + cf.tcxo + ' gap=' + cf.gap + ' vfreq=' + cf.vfreq + ' vfreqd=' + cf.vfreqd + ' vshift=' + cf.vshift + ' vvol=' + cf.vvol + ' vmic=' + cf.vmic + ' vrete=' + cf.vrete + ' chip=SX1278 fw=prova\\n';
      else if (cmd === 'CALL') { const ch = board.restartOnCall && cf.call !== arg.toUpperCase(); cf.call = arg.toUpperCase(); out = 'OK nominativo ' + cf.call + '\\n'; if (ch) { out += 'riavvio per annunciare il nome Bluetooth "VoLoRa-V3 ' + cf.call + '"...\\n'; board.restartCount = (board.restartCount || 0) + 1; if (board.dropOnRestart) setTimeout(() => board.drop && board.drop(), 150); } }
      else if (cmd === 'POWER') { const v = parseInt(arg, 10); if (v >= cf.pmin && v <= cf.pmax) { cf.power = v; out = 'potenza normale ' + v + ' dBm\\n'; } else out = 'ERR POWER da ' + cf.pmin + ' a ' + cf.pmax + ' dBm\\n'; }
      else if (cmd === 'FREQ') { cf.freq = arg; out = 'OK frequenza ' + arg + ' MHz\\n'; }
      else if (cmd === 'MODO') { const to = { DATI: 0, VSTD: 1, VDIR: 2 }[arg.toUpperCase()], restart = (cf.mode === 0) !== (to === 0); cf.mode = to; if (to === 0) board.voiceMode = false; out = restart ? '[modo] passo al modo X: riavvio\\n' : '[voce] passo a caldo alla voce X (nessun riavvio), heap libero 80000 byte\\n'; if (restart && board.dropOnRestart) setTimeout(() => board.drop && board.drop(), 150); }
      else if (cmd === 'GPS') { cf.gps = /ON/i.test(arg) ? 1 : 0; out = 'OK GPS\\n'; }
      else if (cmd === 'VTROVATE') { const f = board.found || []; out = 'RICERCA attiva: annunci miei 3 (rimandati per canale occupato 0), ora UTC assente (a tempo), slot 2 di 4, trovate ' + f.length + '\\n' + f.map((x, i) => 'TROVATA ' + x.call + ' ' + x.info + (i === 0 ? ' *' : '') + ' ' + x.ago + ' s fa').join('\\n') + (f.length ? '\\n' : ''); }
      else if (cmd === 'AVVISO') { const a = board.avviso; const sv = arg.toUpperCase(); if (sv === 'SI' || sv === 'NO') { if (a) { board.avvisoRisposta = sv; board.avviso = null; out = 'OK risposta ' + sv + ' al nodo ' + a.da + '\\n'; } else out = 'ERR AVVISO: nessun avviso in attesa\\n'; } else out = a ? 'AVVISO DA ' + a.da + ' ' + a.cosa + (a.orig ? ' MITTENTE ' + a.orig : '') + ' ' + (a.sec || 17) + ' s\\n' : 'AVVISO NESSUNO\\n'; }
      else if (cmd === 'VCALL') { out = 'OK chiamo ' + arg.toUpperCase() + ' (25 s)\\n'; }
      else if (cmd === 'VRETE') { cf.vrete = /^ON/i.test(arg) ? 1 : 0; out = 'OK voce via rete ' + (cf.vrete ? 'ACCESA' : 'SPENTA') + '\\n'; }
      else if (cmd === 'BEACON') { cf.beacon = /ON/i.test(arg) ? 1 : 0; out = 'OK beacon\\n'; }
      else if (cmd === 'TCXO') { cf.tcxo = /ON/i.test(arg) ? 1 : 0; out = 'OK tcxo\\n'; }
      else if (['LOC', 'GAP'].includes(cmd)) { cf[cmd.toLowerCase()] = arg; out = 'OK ' + cmd + ' ' + arg + '\\n'; }
      else if (cmd === 'VOL') { cf.vvol = arg; out = 'OK volume\\n'; }
      else if (cmd === 'VMIC') { cf.vmic = arg; out = 'OK microfono\\n'; }
      else if (cmd === 'MICMIS') {                       // misura del fondo: la prima volta silenzio, la seconda voce (come la prova del microfono), poi silenzio
        board.micCalls = (board.micCalls || 0) + 1;
        const seq = board.micSeq || [{ fondo: -61, min: -63, max: -58, frames: 75 }, { fondo: -30, min: -45, max: -20, frames: 75 }];
        const s = seq[(board.micCalls - 1) % seq.length];
        out = '[mic] misuro il fondo per 3 s: stai in silenzio\\nCFG MIC fondo=' + s.fondo + ' min=' + s.min + ' max=' + s.max + ' frames=' + s.frames + '\\n';
      }
      else if (cmd === 'TONI') {
        out = 'CFG AUDIO f=500 base=-80.0 tone=-40.0\\nCFG AUDIO f=1000 base=-80.0 tone=-35.0\\nCFG AUDIO f=2000 base=-80.0 tone=-50.0\\nCFG AUDIO m1 rms=-60.0 agc=-70.0 dc=1.0\\n';
        if (/RF/i.test(arg)) out += board.rfIngress ? 'CFG AUDIO rf f=500 base=-60.0 tone=-40.0\\nCFG AUDIO rf f=1000 base=-60.0 tone=-35.0\\nCFG AUDIO rf f=2000 base=-60.0 tone=-50.0\\nCFG AUDIO m2 rms=-40.0 agc=-50.0 dc=1.0\\nCFG AUDIO rf pkts=20 len=120\\n'
          : 'CFG AUDIO rf f=500 base=-80.0 tone=-40.0\\nCFG AUDIO rf f=1000 base=-80.0 tone=-35.0\\nCFG AUDIO rf f=2000 base=-80.0 tone=-50.0\\nCFG AUDIO m2 rms=-60.0 agc=-70.0 dc=1.0\\nCFG AUDIO rf pkts=20 len=120\\n';
        out += 'CFG AUDIO fine\\n';
      }
      else if (cmd === 'PROVACODEC') { out = '[codec] memoria libera prima 82804 byte (blocco massimo 60000), dopo l\\'allocazione 34000\\nCFG CODEC raw=-28.0 rawpeak=9000 dec=-30.0 decpeak=8000 encms=900 decms=600 frames=75\\n[codec] memoria libera alla fine 82804 byte (prima 82804)\\n'; }
      else if (cmd === '?') out = 'comandi: CALL <nominativo> | POWER <dBm> | ...\\n';
      else out = 'OK ' + text + '\\n';
      const bytes = Array.from(new TextEncoder().encode(out));
      const parts = []; for (let i = 0; i < bytes.length || i === 0; i += 100) parts.push(bytes.slice(i, i + 100));
      parts.forEach((pt, k) => setTimeout(() => evt.notify(w(0x93, k, k === parts.length - 1 ? 1 : 0, pt)), 5 + 5 * k));
    }
    else if (b[0] === 0x31) { board.sysopTx = Array.from(b.slice(1)); board.sysopTxCount = (board.sysopTxCount || 0) + 1; evt.notify(w(0x90, board.sysopEsito === undefined ? 1 : board.sysopEsito)); }
    else if (b[0] === 0x03) { board.timeCmds = (board.timeCmds || []); board.timeCmds.push(Array.from(b)); evt.notify(w(0x8B, 1, 1, be(100, 2))); }
    else if (b[0] === 0x22) { const len = b[1]; const t = new TextDecoder().decode(b.slice(2, 2 + len)); const okv = len >= 1 && b.length === 2 + len && /^[\\x20-\\x7E]{1,150}$/.test(t) && !/[{}]/.test(t); board.sentTexts = board.sentTexts || []; if (okv) board.sentTexts.push(t); evt.notify(w(0x8C, okv ? 1 : 0)); }
    else if (b[0] === 0x10) {
      const obj = rd(b, 1, 2), kind = b[3], size = rd(b, 4, 3), crc = rd(b, 7, 4), nl = b[15];
      const lends = Array.from({ length: nl }, (_, i) => rd(b, 16 + 3 * i, 3));
      let p = 16 + 3 * nl; const dl = b[p]; const dest = new TextDecoder().decode(b.slice(p + 1, p + 1 + dl)); p += 1 + dl; const nn = b[p]; const name = new TextDecoder().decode(b.slice(p + 1, p + 1 + nn)); const pv = p + 1 + nn; const via = b.length > pv ? new TextDecoder().decode(b.slice(pv + 1, pv + 1 + b[pv])) : ''; const radioOnly = b.length === pv + 2 + (b.length > pv ? b[pv] : 0) && b[b.length - 1] === 1;
      board.beginCount = (board.beginCount || 0) + 1;
      if (board.voiceMode) { ev(0x82, be(obj, 2), 10); return; }                                // scheda in modo Voce (firmware V3): ERR_MODE, niente oggetti
      if (board.askMode) { board.askReq = { obj, kind, size, dest, via, radioOnly }; board.askCount = (board.askCount || 0) + 1; ev(0x82, be(obj, 2), 11); return; }   // scheda in modo Voce: chiede al destinatario in voce (ERR_ASKING)
      if (!board.pos || board.noPosition) { ev(0x82, be(obj, 2), 4); return; }
      if (board.abortPlan && board.abortPlan.length) { const [reason, retry] = board.abortPlan.shift(); ev(0x81, be(obj, 2), be(7, 3), 5, be(BLOCK, 2)); ev(0x96, be(obj, 2), reason, retry); ev(0x86, be(obj, 2), 1); return; }      // il nodo interrompe: E_ABORT poi E_DONE fallito
      if (board.sess) { ev(0x82, be(obj, 2), 1); return; }
      board.sess = { obj, kind, size, crc, dest, name, lends, n: Math.ceil(size / BLOCK), idx: 0, cache: new Map(), partial: new Map(), asked: new Set(), sent: new Map() };
      ev(0x81, be(obj, 2), be(7, 3), 5, be(BLOCK, 2)); prefetch(); setTimeout(radioStep, 15);
      if (board.phases) { ev(0x92, 1, 10, 255, 0, 0, 0, 0); ev(0x92, 2, 10, 255, 0, 0, 214, 0); ev(0x92, 3, 10, 0, 0, 0, 214, 0); ev(0x92, 4, 0, 0, 0, 0, 214, 0); ev(0x92, 4, 0, 0, 8, 8, 214, 1); ev(0x92, 5, 0, 255, 0, 0, 214, 0); }
    } else if (b[0] === 0x12) { const s = board.sess; if (s && s.obj === rd(b, 1, 2)) { board.sess = null; ev(0x86, be(s.obj, 2), 2); } }
    else if (b[0] === 0x13) { const s = board.sess; board.resumed++; if (s) { s.asked.clear(); s.partial.clear(); prefetch(); setTimeout(radioStep, 15); } }
    else if (b[0] === 0x14) board.rxAck = rd(b, 1, 2);
  };
  dataIn.writeValueWithoutResponse = async v => {
    const b = new Uint8Array(v.buffer || v); board.writes++; board.maxWrite = Math.max(board.maxWrite, b.length);
    if (b.length > board.mtuLimit) throw new Error('GATT: valore troppo lungo');
    if (!board.connected) throw new Error('scollegato');
    const s = board.sess; if (!s) return; const off = rd(b, 2, 3), k = Math.floor(off / BLOCK);
    if (rd(b, 0, 2) !== s.obj || !s.asked.has(k) || s.cache.has(k)) return;
    const start = k * BLOCK, ln = Math.min(BLOCK, s.size - start); const part = s.partial.get(k) || []; if (off !== start + part.length) return;
    part.push(...b.slice(5)); s.partial.set(k, part);
    if (part.length === ln) { s.cache.set(k, new Uint8Array(part)); s.partial.delete(k); }
  };
  const service = { getCharacteristic: async u => ({ [U('4')]: cmd, [U('5')]: dataIn, [U('6')]: evt, [U('7')]: dataOut })[u] };
  const dev = { id: 'AA:BB:CC:DD:EE:FF', name: 'VoLoRa-T3', gatt: {}, addEventListener: (t, f) => (listeners[t] = listeners[t] || []).push(f) };
  board.connected = false;
  dev.gatt.connect = async () => { board.connected = true; dev.gatt.connected = true; return { getPrimaryService: async u => { if (u !== SERVICE) throw new Error('servizio'); return service; } }; };
  dev.gatt.disconnect = () => { board.connected = false; dev.gatt.connected = false; };
  board.drop = () => { board.connected = false; dev.gatt.connected = false; if (board.sess) { board.sess.asked.clear(); board.sess.partial.clear(); } (listeners.gattserverdisconnected || []).forEach(f => f({})); };
  board.radioReceive = (obj, kind, data, from) => {
    const c = Array.from(from).map(x => x.charCodeAt(0));
    evt.notify(w(0x87, be(obj, 2), kind, be(data.length, 3), be(crc32(data), 4), c.length, c));
    for (let off = 0; off < data.length; off += 100) dataOut.notify(w(be(obj, 2), be(off, 3), Array.from(data.slice(off, off + 100))));
  };
  board.requestCount = 0;
  Object.defineProperty(navigator, 'bluetooth', { value: { requestDevice: async o => { board.requestCount++; board.filters = o; return dev; } }, configurable: true });
  // BleClient finto (plugin @capacitor-community/bluetooth-le dell'app Android) sopra le stesse caratteristiche: serve a provare app/src/ble-shim.js
  board.makeBleClient = () => {
    const map = { [U('4')]: cmd, [U('5')]: dataIn, [U('6')]: evt, [U('7')]: dataOut };
    const calls = board.bleCalls = [];
    const bad = view => { if (!(view instanceof DataView)) throw new Error('il plugin vuole un DataView'); return new Uint8Array(view.buffer, view.byteOffset, view.byteLength); };
    board.dropBle = () => { board.connected = false; if (board.sess) { board.sess.asked.clear(); board.sess.partial.clear(); } if (board.bleOnDisconnect) board.bleOnDisconnect('AA:BB:CC'); };
    board.drop = board.dropBle;
    return {
      initialize: async o => { calls.push(['initialize', o]); },
      requestDevice: async o => { calls.push(['requestDevice', o]); board.requestCount++; return { deviceId: 'AA:BB:CC', name: 'VoLoRa-V3 IU5HJU' }; },
      connect: async (id, onDisconnect) => { board.connected = true; board.bleOnDisconnect = onDisconnect; calls.push(['connect', id]); },
      disconnect: async () => { board.connected = false; },
      getMtu: async () => { calls.push(['getMtu']); return board.mtu || 185; },
      requestConnectionPriority: async (id, p) => { calls.push(['priority', p]); },
      isBonded: async () => { calls.push(['isBonded']); if (board.bonded) return true; if (board.bondAfter !== undefined && --board.bondAfter < 0) { board.bonded = true; return true; } return false; },      // bondAfter: dopo quante domande la scheda risulta abbinata (l'utente scrive il codice)
      createBond: async id => { calls.push(['createBond', id]); if (board.bondAfter === undefined) board.bonded = true; },
      startNotifications: async (id, svc, ch, cb) => { if (svc !== SERVICE) throw new Error('servizio'); map[ch]._l.push(e => cb(e.target.value)); },
      write: async (id, svc, ch, view) => { if (board.failWrites > 0) { board.failWrites--; calls.push(['writeFail']); throw new Error('Writing characteristic failed with status code 201.'); } return map[ch].writeValue(bad(view)); },
      writeWithoutResponse: async (id, svc, ch, view) => map[ch].writeValueWithoutResponse(bad(view))
    };
  };
  window.__telFast = true;
})();
`;
