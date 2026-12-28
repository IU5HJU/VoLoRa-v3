// VoLoRa Chat: schermate della modalita' chat sopra la MEMORIA dei messaggi (store.js). Passo 2-3a (21/12/2026): il collegamento con la scheda e' nativo (native.js, ChatBleService); la ricezione dei messaggi NON c'e' ancora (3b) e il vocale non c'e' ancora (Codec2, passo 4):
// i testi che scrivi si salvano «in coda». Funziona SENZA Internet: nessuna richiesta di rete.
(function () {
  'use strict';
  var $ = function (id) { return document.getElementById(id); };
  var R = window.VLRouting, S = null, cur = null;
  var VOICE_BPS = 150, MAX_S = 30, RATE_BPS = 3200;      // Codec2 1200: 150 byte al secondo; velocita' netta ideale di R7 per la stima mostrata

  function el(tag, cls, text) { var e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; }
  function mmss(s) { s = Math.round(s || 0); return Math.floor(s / 60) + ':' + ('0' + (s % 60)).slice(-2); }
  function kb(b) { return b < 1000 ? b + ' B' : (b / 1000).toFixed(1).replace('.', ',') + ' kB'; }
  function pad(n) { return ('0' + n).slice(-2); }
  function hhmm(ts) { var d = new Date(ts); return pad(d.getHours()) + ':' + pad(d.getMinutes()); }
  function dayStart(ts) { var d = new Date(ts); d.setHours(0, 0, 0, 0); return d.getTime(); }
  function dayLabel(ts) { var t = dayStart(Date.now()), d = dayStart(ts); if (d === t) return 'Oggi'; if (d === t - 86400000) return 'Ieri'; var x = new Date(ts); return pad(x.getDate()) + '/' + pad(x.getMonth() + 1) + '/' + x.getFullYear(); }
  function listTime(ts) { if (!ts) return ''; var t = dayStart(Date.now()), d = dayStart(ts); if (d === t) return hhmm(ts); if (d === t - 86400000) return 'ieri'; var x = new Date(ts); return pad(x.getDate()) + '/' + pad(x.getMonth() + 1); }
  function toast(t) { var e = $('toast'); e.textContent = t; e.hidden = false; clearTimeout(toast.t); toast.t = setTimeout(function () { e.hidden = true; }, 2600); }
  function wave(box, n, played, seed) {
    var s = seed || 7; box.textContent = '';
    for (var i = 0; i < n; i++) { s = (s * 1103515245 + 12345) & 0x7fffffff; var b = document.createElement('i'); b.style.height = (6 + s % 22) + 'px'; if (i < played) b.className = 'p'; box.appendChild(b); }
  }
  function tickOf(m) {
    if (m.dir !== 'out') return null;
    if (m.state === 'phone') return ['\u2713\u2713', 'tick'];                       // il TELEFONO del destinatario ha il messaggio
    if (m.state === 'delivered') return ['\u2713', 'tick'];                         // la scheda del destinatario ha risposto (ACK radio)
    if (m.state === 'sent') return ['\u2713', 'tick w'];
    if (m.state === 'failed' || m.state === 'interrupted') return ['!', 'tick x'];
    return null;
  }
  // ----- la radio nella bolla (22/12/2026, mockup C): gradino e fase, dettaglio al tocco. Dati: E_BEGIN_OK (gradino, tempo) e E_PHASE (negoziazione), come la pagina del telefono.
  var RUNGS = [[150, 50], [100, 50], [50, 25], [500, 6], [500, 7], [250, 7], [250, 8], [250, 9], [125, 9], [125, 10], [125, 12], [62.5, 12], [31.25, 12], [15.6, 12], [7.8, 12]];
  function rungKind(r) { return r >= 0 && r < 3 ? 'FSK' : 'LoRa'; }
  function rungDet(r) { return RUNGS[r] ? (r < 3 ? RUNGS[r][0] + ' kbit/s' : RUNGS[r][0] + ' kHz SF' + RUNGS[r][1]) : ''; }
  function faseTxt(e) {
    var k = rungKind(e.cur), kt = rungKind(e.target), lv = e.level ? ', livello ' + e.level + ' dBm' : '';
    switch (e.phase) {
      case 1: return 'Cerco il destinatario (HELLO a R' + e.cur + ', ' + k + ')';
      case 2: return 'Misuro il livello del collegamento' + lv;
      case 3: return 'Passo a R' + e.target + ' ' + kt + ' (' + rungDet(e.target) + ')';
      case 4: return e.fresh ? (e.exp > 0 ? 'Prova a R' + e.target + ' ' + kt + ': ' + e.rec + ' su ' + e.exp + ' ricevute' + lv + ' - ' + (e.rec >= 0.9 * e.exp ? 'regge' : 'non regge, scendo') : 'Prova a R' + e.target + ' ' + kt + ': nessuna risposta, scendo al gradino piu\' lento') : 'Provo R' + e.target + ' ' + kt + ' (' + rungDet(e.target) + ')';
      case 5: return 'Invio a R' + e.cur + ' ' + k + ' (' + rungDet(e.cur) + ')';
      case 6: return 'Risincronizzo il collegamento';
      default: return '';
    }
  }
  function faseOra(e, r) {
    var cq = r.dest === 'CQ';
    switch (e.phase) {
      case 1: return cq ? 'Cerco le stazioni in ascolto (HELLO a R' + e.cur + ' ' + rungKind(e.cur) + '). Il CQ di gruppo apre 8 slot di risposta e ripete i giri finche\' non ci sono novita\': di solito da 50 a 80 secondi, anche con una sola stazione in ascolto.' : 'Cerco il destinatario (HELLO a R' + e.cur + ' ' + rungKind(e.cur) + '): risponde quando e\' in ascolto, di solito pochi secondi.';
      case 2: return 'Misuro il livello del collegamento' + (e.level ? ' (' + e.level + ' dBm)' : '') + ' per scegliere il gradino';
      case 3: return 'Passo a R' + e.target + ' ' + rungKind(e.target) + ' (' + rungDet(e.target) + ')';
      case 4: return 'Provo R' + e.target + ' ' + rungKind(e.target) + ': mando 8 pacchetti di prova' + (e.fresh && e.exp > 0 ? ' (' + e.rec + ' su ' + e.exp + ' ricevuti)' : '');
      case 5: return 'Invio i dati a R' + e.cur + ' ' + rungKind(e.cur) + ' (' + rungDet(e.cur) + ')';
      case 6: return 'Risincronizzo il collegamento';
      default: return '';
    }
  }
  var radio = {};      // per messaggio in invio: { rung, eta, t0, righe: [{t, txt}] }  (a fine invio si salva in meta.radio)
  function radioDi(id) { return radio[id] || (radio[id] = { rung: -1, eta: 0, t0: Date.now(), righe: [] }); }
  function radioRiga2(r, txt) { r.righe.push({ t: Date.now(), txt: txt }); }
  // «cosa sta facendo la scheda adesso» (richiesta dell'autore, 22/12/2026: l'avviso a R5 e la ricerca del CQ restano, ma l'operatore deve capire in cosa consiste l'attesa)
  function radioOra(id, txt) { var r = radioDi(id); r.ora = txt; r.oraDa = Date.now(); }
  function radioRiga(id, txt) { var r = radioDi(id); r.righe.push({ t: Date.now(), txt: txt }); while (r.righe.length > 16) r.righe.shift(); }
  function radioRow(m, rd) {
    var row = el('div', 'rl'), r = rd.rung, lento = rd.eta > 120;       // «lento» solo se il tempo stimato dei DATI e' lungo (il gradino da solo non basta: R10 puo' voler dire 5 s per un testo)
    if (r >= 0) { var g = el('span', 'rg' + (r < 3 ? ' fsk' : lento ? ' slow' : ''), 'R' + r); row.appendChild(g); row.appendChild(el('span', '', rungKind(r) + ' ' + rungDet(r))); }
    else row.appendChild(el('span', '', 'radio: in attesa della scheda'));
    if (m.state === 'sending' && rd.eta) row.appendChild(el('span', lento ? 'lento' : '', (lento ? 'lento \u00b7 ' : '') + 'dati: circa ' + (rd.eta > 120 ? Math.round(rd.eta / 6) / 10 + ' min' : rd.eta + ' s')));
    if (m.state !== 'sending' && rd.durataS) row.appendChild(el('span', '', 'in ' + (rd.durataS > 120 ? Math.round(rd.durataS / 6) / 10 + ' min' : rd.durataS + ' s')));
    row.appendChild(el('span', 'det', 'dettaglio \u203a'));
    if (m.state === 'sending' && rd.ora) { var nw = el('div', 'now'); nw.dataset.da = rd.oraDa; nw.appendChild(el('span', 'tx', '\u25b8 ' + rd.ora)); nw.appendChild(el('span', 'sec', ' \u00b7 da ' + Math.max(0, Math.round((Date.now() - rd.oraDa) / 1000)) + ' s')); row.appendChild(nw); }
    row.addEventListener('click', function (ev) { ev.stopPropagation(); dettaglioRadio(m, rd); });
    return row;
  }
  function hms(t) { var d = new Date(t); return pad(d.getHours()) + ':' + pad(d.getMinutes()) + ':' + pad(d.getSeconds()); }
  function dettaglioRadio(m, rd) {
    var body = el('div'), tb = el('table', 'rtab');
    (rd.righe || []).forEach(function (x) { var tr = el('tr'); tr.appendChild(el('td', '', hms(x.t))); tr.appendChild(el('td', '', x.txt)); tb.appendChild(tr); });
    if (!(rd.righe || []).length) { var tr0 = el('tr'); tr0.appendChild(el('td', '', '-')); tr0.appendChild(el('td', '', 'Nessuna notizia dalla radio.')); tb.appendChild(tr0); }
    body.appendChild(tb);
    var lento = rd.eta > 120;
    if (m.state === 'sending') body.appendChild(el('div', 'warnbox', 'Il tempo che vedi e\' soprattutto ATTESA, non trasmissione. Tempi misurati a banco: avviso a R5 10 s (20 s per un CQ), ricerca del destinatario 3 s (diretto) o da 50 a 100 s (CQ di gruppo), prove del gradino 5 s; i dati veri di un testo durano 1-2 s, un\'immagine da 9 kB circa 12 s.'));
    if (lento && m.state === 'sending') body.appendChild(el('div', 'warnbox', 'Invio lungo: a R' + rd.rung + ' ci vogliono circa ' + (rd.eta > 120 ? Math.round(rd.eta / 6) / 10 + ' minuti' : rd.eta + ' secondi') + '. Puoi annullare e mandare qualcosa di piu\' piccolo.'));
    var bt = [{ label: 'Chiudi' }];
    if (m.state === 'sending' && window.VLBle && window.VLBle.disponibile) bt.unshift({ label: 'Annulla l\'invio', cls: 'bad', fn: function () { window.VLBle.annulla().catch(function () { /* nessun invio */ }); } });
    modal('Radio \u00b7 invio a ' + (m.to === 'CQ' ? 'tutti (CQ)' : m.to), body, bt);
  }
  setInterval(function () { var sd = document.querySelectorAll('#msgs .sdur'); for (var k = 0; k < sd.length; k++) { var t0 = parseInt(sd[k].dataset.t0, 10); if (t0) sd[k].textContent = sd[k].textContent.replace(/da \d+ s/, 'da ' + Math.max(0, Math.round((Date.now() - t0) / 1000)) + ' s'); } var l = document.querySelectorAll('#msgs .now'); for (var i = 0; i < l.length; i++) { var da = parseInt(l[i].dataset.da, 10), sp = l[i].querySelector('.sec'); if (sp && da) sp.textContent = ' \u00b7 da ' + Math.max(0, Math.round((Date.now() - da) / 1000)) + ' s'; } }, 1000);
  var progress = {};      // percentuale dell'invio in corso, per messaggio (non si salva)
  // via nodo (25/12/2026): che cosa il nodo ha saputo dal reflector sul destinatario (fascia nel nibble alto dell'ACK del nodo; l'ultimo nodo che l'ha sentita, fino a 24 ore)
  function reteTxt(c) {
    if (!c) return '';
    if (c === 1) return ' \u00b7 destinatario sentito da un nodo da meno di 10 min';
    if (c === 14) return ' \u00b7 destinatario non trovato in rete, provo in radio';
    var f = { 2: '10-30 min', 3: '30-60 min', 4: '1-3 ore', 5: '3-6 ore', 6: '6-12 ore', 7: '12-24 ore' }[c];
    return f ? ' \u00b7 via Internet, destinatario sentito da un nodo ' + f + ' fa' : '';
  }
  function stateText(m) {
    if (m.dir === 'in') return m.state === 'partial' ? 'incompleto' : '';
    if (m.state === 'sending') { var pr = progress[m.id] || {}, t0 = (radio[m.id] || {}).t0; return 'in invio' + (pr.pct ? ' ' + pr.pct + '%' : '') + (t0 ? ' \u00b7 da ' + Math.round((Date.now() - t0) / 1000) + ' s' : ''); }
    if (m.state === 'failed' && m.meta && m.meta.err) return 'non consegnato: ' + m.meta.err;
    var vn = m.meta && m.meta.via ? ' \u00b7 via nodo ' + m.meta.via : '';
    if ((m.state === 'sent' || m.state === 'sending') && m.meta && m.meta.nodo) return 'al nodo ' + (m.meta.via || '') + reteTxt(m.meta.rete);
    if (m.state === 'sent' && vn) return 'al nodo ' + m.meta.via;
    return { queued: 'in coda', sent: 'inviato', delivered: m.kind === 'text' ? 'alla scheda del destinatario' : 'consegnato alla scheda', phone: 'ricevuto dal telefono', failed: 'non consegnato', interrupted: 'interrotto' }[m.state] || '';
  }

  var PLAY_SVG = '<svg viewBox="0 0 10 12"><path d="M0 0l10 6-10 6z"/></svg>', STOP_SVG = '<svg viewBox="0 0 10 12"><path d="M1 1h8v10H1z"/></svg>', suonando = null;
  function fineSuono() { if (suonando) { suonando.btn.innerHTML = PLAY_SVG; suonando = null; } }
  async function suonaVocale(m, btn) {
    if (suonando && suonando.id === m.id) { try { await window.VLBle.fermaRiproduci(); } catch (e) { /* gia' fermo */ } fineSuono(); return; }
    if (suonando) { fineSuono(); }
    var ab = await S.getData(m.id); if (!ab) { toast('Vocale non disponibile'); return; }
    try { await window.VLBle.riproduci(ab); suonando = { id: m.id, btn: btn }; btn.innerHTML = STOP_SVG; } catch (e) { toast('Non riesco a riprodurre: ' + (e && e.message || e)); }
  }

  // ----- modale
  function modal(title, bodyNode, buttons) {
    $('m-title').textContent = title; var b = $('m-body'); b.textContent = ''; if (bodyNode) b.appendChild(bodyNode);
    var bt = $('m-btns'); bt.textContent = '';
    (buttons || []).forEach(function (x) { var k = el('button', x.cls || '', x.label); k.addEventListener('click', function () { if (x.keep !== true) closeModal(); if (x.fn) x.fn(); }); bt.appendChild(k); });
    $('modal').hidden = false;
  }
  function closeModal() { $('modal').hidden = true; }
  $('modal').addEventListener('click', function (e) { if (e.target === $('modal')) closeModal(); });
  function confirmBox(title, text, label, fn) { modal(title, el('div', '', text), [{ label: 'Annulla' }, { label: label, cls: 'd', fn: fn }]); }

  // ----- elenco
  function avText(c) { return c.id === 'CQ' ? 'CQ' : c.kind === 'node' ? 'N' : c.id.slice(0, 2); }
  function avCls(c) { return c.kind === 'cq' ? 'g' : c.kind === 'node' ? 'n' : ''; }
  async function renderList() {
    var chats = (await S.listChats()).filter(function (c) { return c.lastTs > 0; }), box = $('list'); box.textContent = '';      // una chat senza messaggi non compare (come WhatsApp)
    var u = await S.usage(); $('mem').textContent = 'memoria: ' + u.messages + ' messaggi, ' + kb(u.bytes);
    if (!chats.length) {
      var e = el('div', 'empty'); e.appendChild(el('b', '', 'Nessuna chat')); e.appendChild(el('div', '', 'Tocca + per scrivere a un nominativo.')); box.appendChild(e); return;
    }
    chats.forEach(function (c) {
      var it = el('div', 'it'), av = el('div', 'av ' + avCls(c), avText(c)), m = el('div', 'm'), l1 = el('div', 'l1'), b = el('b', '', c.name), l2 = el('div', 'l2');
      if (c.kind === 'node') b.appendChild(el('span', 'chip', 'nodo'));
      l1.appendChild(b); l1.appendChild(el('span', 't', listTime(c.lastTs)));
      var prev = el('span', '', ''), last = c.last, pre = '';
      if (last && last.dir === 'in' && c.kind === 'cq' && last.from) pre = last.from + ': ';
      var tk = last ? tickOf(last) : null; if (tk) { var t = el('span', tk[1], tk[0]); prev.appendChild(t); prev.appendChild(document.createTextNode(' ')); }
      prev.appendChild(document.createTextNode(pre + (c.preview || '') + (last && last.dir === 'out' && (last.state === 'failed' || last.state === 'interrupted') ? ' \u00b7 ' + stateText(last) : '')));
      l2.appendChild(prev); l2.appendChild(c.unread ? el('span', 'bd', String(c.unread)) : el('span'));
      m.appendChild(l1); m.appendChild(l2); it.appendChild(av); it.appendChild(m);
      it.addEventListener('click', function () { openChat(c.id); });
      box.appendChild(it);
    });
  }

  // ----- conversazione
  function bubble(m, urls) {
    var b = el('div', 'b ' + m.dir);
    if (m.dir === 'in' && cur === 'CQ' && m.from) b.appendChild(el('div', 'meta', m.from));
    if (m.meta && m.meta.fwd) b.appendChild(el('div', 'fwd', '\u21aa inoltrato' + (m.meta.fwd === '?' ? '' : ' (da ' + m.meta.fwd + ')')));
    if (m.kind === 'text') { b.appendChild(el('div', 'txt', m.text || '')); }
    else if (m.kind === 'voice') {
      var vm = el('div', 'vm'), p = el('button', 'play'); p.innerHTML = PLAY_SVG; p.disabled = !(window.VLBle && window.VLBle.disponibile); p.title = p.disabled ? 'Si ascolta solo nell\'app per Android' : 'Ascolta';
      (function (btn, msg) { btn.addEventListener('click', function () { suonaVocale(msg, btn); }); })(p, m);
      var w = el('div', 'wv'); wave(w, 26, 0, m.id * 7 + 3);
      vm.appendChild(p); vm.appendChild(w); vm.appendChild(el('div', 'dur', mmss(m.dur))); b.appendChild(vm);
    } else if (m.kind === 'image') {
      var img = el('img', 'pic'); img.alt = 'immagine'; urls.push({ id: m.id, img: img }); b.appendChild(img); img.addEventListener('click', function () { openZoom(m, 'chat'); });
    } else if (m.kind === 'file') {
      var fl = el('div', 'fl'), ext = (m.name || '').split('.').pop().slice(0, 4).toUpperCase() || 'FILE';
      fl.appendChild(el('div', 'fi', ext)); var tx = el('div', ''); tx.appendChild(el('div', 'fn', m.name || 'file')); tx.appendChild(el('div', 'fs', kb(m.size || 0) + ' \u00b7 file')); fl.appendChild(tx); b.appendChild(fl);
    }
    var meta = el('div', 'meta'), left = el('span', ''), right = el('span', '');
    var bits = [];
    if (m.dir === 'in' && m.meta) { if (m.meta.route) bits.push(m.meta.route === 3 ? '\u21aa dal nodo e diretto' : m.meta.route === 2 ? '\u21aa ripetuto da un nodo' : 'diretto'); if (m.meta.rung != null) bits.push('R' + m.meta.rung); if (m.meta.rssi != null) bits.push(m.meta.rssi + ' dBm'); if (m.meta.snr != null) bits.push('SNR ' + m.meta.snr); if (m.meta.distKm != null) bits.push(m.meta.distKm + ' km'); if (m.meta.levels) bits.push('livello ' + m.meta.levels.got + ' di ' + m.meta.levels.total); }
    if (m.kind !== 'text' && m.dir === 'out') bits.push(kb(m.size || 0) + (m.kind === 'voice' ? ' \u00b7 Codec2 1200' : ''));
    var st = stateText(m); if (st) bits.push(st);
    left.textContent = bits.join(' \u00b7 '); if (m.dir === 'out' && m.state === 'sending' && radio[m.id]) { left.className = 'sdur'; left.dataset.t0 = radio[m.id].t0; }
    if (m.state === 'failed' || m.state === 'interrupted') { var rt = el('span', 'lnk', ' Riprova'); rt.addEventListener('click', async function () { await S.updateMessage(m.id, { state: 'queued' }); renderChat(); }); left.appendChild(rt); }
    if (m.state === 'partial') left.className = 'warn';
    right.textContent = hhmm(m.ts) + ' '; var tk = tickOf(m); if (tk) right.appendChild(el('span', tk[1], tk[0]));
    meta.appendChild(left); meta.appendChild(right); b.appendChild(meta);
    if (m.dir === 'out') { var rd0 = m.state === 'sending' ? radio[m.id] : (m.meta && m.meta.radio); if (rd0 && (rd0.rung >= 0 || (rd0.righe || []).length)) b.appendChild(radioRow(m, rd0)); }
    if (m.kind === 'file') { var sv = el('span', 'lnk', 'Salva'); sv.addEventListener('click', function () { saveFile(m); }); meta.insertBefore(sv, right); }
    b.addEventListener('contextmenu', function (e) { e.preventDefault(); msgMenu(m); });
    var pressT = null; b.addEventListener('pointerdown', function () { pressT = setTimeout(function () { msgMenu(m); }, 650); }); ['pointerup', 'pointerleave', 'pointercancel'].forEach(function (ev) { b.addEventListener(ev, function () { clearTimeout(pressT); }); });
    return b;
  }
  function msgMenu(m) { var body = el('div'); var d = el('div', 'mi bad', 'Cancella questo messaggio'); d.addEventListener('click', function () { closeModal(); confirmBox('Cancellare il messaggio?', 'Si cancella solo dal telefono.', 'Cancella', async function () { await S.deleteMessage(m.id); renderChat(); }); }); if (m.dir === 'out' && m.state === 'sending' && window.VLBle && window.VLBle.disponibile) { var an = el('div', 'mi', 'Annulla l\'invio'); an.addEventListener('click', function () { closeModal(); window.VLBle.annulla().catch(function () { /* nessun invio */ }); }); body.appendChild(an); }
    if ((m.kind === 'text' || m.kind === 'image') && (m.state !== 'sending')) { var fw = el('div', 'mi', 'Inoltra a un altro radioamatore'); fw.addEventListener('click', function () { closeModal(); inoltraDlg(m); }); body.appendChild(fw); }
    body.appendChild(d); modal('Messaggio', body, [{ label: 'Chiudi' }]); }
  // ----- inoltro (22/12/2026): copia del testo o dell'immagine, a un'altra chat, in coda come ogni invio. Un'immagine ricevuta si rimanda tale e quale (livelli e dimensioni riletti dal JPEG).
  async function inoltraDlg(m) {
    var body = el('div'), chats = await S.listChats(), inp = document.createElement('input'), err = el('div', 'err');
    var gia = {};
    async function manda(dest) {
      dest = R.norm(dest); if (!dest) return;
      var ab = m.kind === 'image' ? await S.getData(m.id) : null, meta = { fwd: (m.dir === 'in' ? (m.from || '?') : 'io') };
      if (m.kind === 'image') {
        if (!ab) { toast('Immagine non disponibile'); return; }
        try { var info = window.JpegInfo.read(new Uint8Array(ab)); meta.w = info.w; meta.h = info.h; meta.ends = info.ends; } catch (e) { toast('Immagine non rimandabile: ' + e.message); return; }
      }
      await S.ensureChat(dest);
      await S.addMessage({ dir: 'out', kind: m.kind, to: dest, text: m.kind === 'text' ? m.text : undefined, name: m.name, state: 'queued', meta: meta }, ab);
      toast('Inoltrato a ' + (dest === 'CQ' ? 'tutti (CQ)' : dest) + ': parte appena la scheda e\' pronta');
      nextSend(); await renderList();
    }
    body.appendChild(el('div', 'muted', (m.kind === 'image' ? 'L\'immagine' : 'Il testo') + ' parte cosi\' com\'e\', in coda, verso la chat scelta.'));
    chats.forEach(function (c) { if (c.id === cur || gia[c.id]) return; gia[c.id] = 1; var it = el('div', 'mi', c.name || c.id); it.addEventListener('click', function () { closeModal(); manda(c.id); }); body.appendChild(it); });
    if (!gia.CQ && cur !== 'CQ') { var cq = el('div', 'mi', 'CQ \u00b7 tutti'); cq.addEventListener('click', function () { closeModal(); manda('CQ'); }); body.appendChild(cq); }
    inp.placeholder = 'Altro nominativo (per esempio IK5PWR)'; inp.maxLength = 12; inp.autocapitalize = 'characters'; inp.spellcheck = false; inp.style.marginTop = '10px';
    body.appendChild(inp); body.appendChild(err);
    modal('Inoltra a...', body, [{ label: 'Annulla' }, { label: 'Inoltra', cls: 'p', keep: true, fn: function () {
      var k = R.norm(inp.value); if (!/^[A-Z0-9]{1,3}[0-9][A-Z0-9/]{1,8}$/.test(k)) { err.textContent = 'Scegli una chat dall\'elenco o scrivi un nominativo valido.'; return; }
      closeModal(); manda(k);
    } }]);
  }
  var shownUrls = [];
  async function renderChat() {
    var box = $('msgs'); shownUrls.forEach(function (u) { try { URL.revokeObjectURL(u); } catch (e) { /* gia' libero */ } }); shownUrls = [];
    // si resta in fondo se ci si era gia' (o se si e' appena entrati nella chat); chi ha scorso verso l'alto a leggere non viene riportato giu' a ogni avanzamento dell'invio
    var inFondo = box.dataset.chat !== cur || (box.scrollHeight - box.scrollTop - box.clientHeight) < 80; box.dataset.chat = cur;
    var ms = await S.listMessages(cur), urls = []; box.textContent = '';
    var lastDay = null;
    ms.forEach(function (m) { var d = dayStart(m.ts); if (d !== lastDay) { lastDay = d; box.appendChild(el('div', 'day', dayLabel(m.ts))); } box.appendChild(bubble(m, urls)); });
    if (!ms.length) box.appendChild(el('div', 'empty', 'Nessun messaggio. Scrivi il primo.'));
    for (var i = 0; i < urls.length; i++) { var ab = await S.getData(urls[i].id); if (ab) { var u = URL.createObjectURL(new Blob([ab], { type: 'image/jpeg' })); shownUrls.push(u); if (inFondo) urls[i].img.addEventListener('load', function () { box.scrollTop = box.scrollHeight; }); urls[i].img.src = u; } }
    if (inFondo) box.scrollTop = box.scrollHeight;
  }
  function show(id) { ['s-list', 's-chat', 's-files', 's-map', 's-zoom'].forEach(function (s) { $(s).classList.toggle('on', s === id); }); }
  async function openChat(key) {
    cur = key; var c = (await S.listChats()).filter(function (x) { return x.id === key; })[0] || { id: key, name: R.chatName(key), kind: R.chatKind(key) };
    $('c-av').className = 'av ' + avCls(c); $('c-av').textContent = avText(c); $('c-name').textContent = c.name; $('c-sub').textContent = c.kind === 'cq' ? 'messaggi a tutti' : c.kind === 'node' ? 'nodo' : 'chat diretta';
    viaCarica(key);
    $('txt').value = await S.getDraft(key); updateSend();
    await S.markRead(key); await renderChat(); show('s-chat');
  }
  async function closeChat() { if (cur) { await S.setDraft(cur, $('txt').value.trim()); } cur = null; await renderList(); show('s-list'); }
  $('back').addEventListener('click', closeChat);
  $('cmenu').addEventListener('click', function () {
    var body = el('div'), d = el('div', 'mi bad', 'Cancella questa chat'); d.addEventListener('click', function () { closeModal(); confirmBox('Cancellare la chat?', 'Si cancellano tutti i suoi messaggi dal telefono.', 'Cancella', async function () { await S.deleteChat(cur); cur = null; await renderList(); show('s-list'); }); });
    body.appendChild(d); modal(cur === 'CQ' ? 'CQ \u00b7 tutti' : cur, body, [{ label: 'Chiudi' }]);
  });


  // ----- schede in fondo: File e immagini, zoom (v34, 23/12/2026)
  var mediaFilter = 'all', mediaUrls = [], zoomUrl = null, zoomMsg = null, zoomFrom = 'list';
  function goTab(t) {
    if (t === 'chat') { show('s-list'); return; }
    if (t === 'media') { openMedia(); return; }
    if (t === 'map') { openMap(); return; }
    toast('La scheda di configurazione arriva presto');
  }
  Array.prototype.forEach.call(document.querySelectorAll('.nav [data-tab]'), function (d) { d.addEventListener('click', function () { goTab(d.dataset.tab); }); });
  async function openMedia() { show('s-files'); await renderMedia(); }
  async function renderMedia() {
    var box = $('f-grid'); mediaUrls.forEach(function (u) { URL.revokeObjectURL(u); }); mediaUrls = [];
    var q = R.norm($('f-q').value || ''), all = await S.listMedia(), tot = 0, bytes = 0, ni = 0, nf = 0;
    all.forEach(function (m) { tot++; bytes += m.size || 0; if (m.kind === 'image') ni++; else nf++; });
    $('f-sum').textContent = ni + ' immagini, ' + nf + ' file \u00b7 ' + kb(bytes);
    var ms = all.filter(function (m) { return (mediaFilter === 'all' || m.kind === mediaFilter) && (!q || (m.dir === 'in' ? (m.from || '') : (m.to || '')).indexOf(q) >= 0); });
    box.textContent = ''; var last = null, imgs = [];
    ms.forEach(function (m) {
      var d = dayStart(m.ts); if (d !== last) { last = d; box.appendChild(el('div', 'day', dayLabel(m.ts))); }
      var t = el('div', 'ft'), who = m.dir === 'in' ? (m.from || '?') : ('a ' + (m.to === 'CQ' ? 'CQ' : (m.to || '?')));
      if (m.kind === 'image') { var im = el('img'); im.alt = 'immagine'; t.appendChild(im); imgs.push({ id: m.id, img: im }); }
      else { var ext = (m.name || '').split('.').pop().slice(0, 4).toUpperCase() || 'FILE'; t.appendChild(el('div', 'fx', ext)); t.appendChild(el('div', 'fnm', m.name || 'file')); }
      t.appendChild(el('div', 'who', who));
      t.addEventListener('click', function () { if (m.kind === 'image') openZoom(m, 'files'); else saveFile(m); });
      box.appendChild(t);
    });
    if (!ms.length) box.appendChild(el('div', 'empty', tot ? 'Nessun risultato.' : 'Nessuna immagine o file. Quelli ricevuti e inviati compariranno qui, da tutte le chat.'));
    for (var i = 0; i < imgs.length; i++) { var ab = await S.getData(imgs[i].id); if (ab) { var u = URL.createObjectURL(new Blob([ab], { type: 'image/jpeg' })); mediaUrls.push(u); imgs[i].img.src = u; } }
  }
  Array.prototype.forEach.call(document.querySelectorAll('.fbar [data-f]'), function (b) { b.addEventListener('click', function () { mediaFilter = b.dataset.f; Array.prototype.forEach.call(document.querySelectorAll('.fbar [data-f]'), function (x) { x.classList.toggle('on', x === b); }); renderMedia(); }); });
  $('f-q').addEventListener('input', function () { renderMedia(); });

  // zoom: pizzico con due dita, trascinamento, doppio tocco 1x/2x (senza librerie)
  var zs = { sc: 1, x: 0, y: 0, pts: {}, d0: 0, sc0: 1, last: 0, mv: false };
  function zApply() { $('z-img').style.transform = 'translate(' + zs.x + 'px,' + zs.y + 'px) scale(' + zs.sc + ')'; }
  function zClamp() {
    var st = $('z-stage').getBoundingClientRect(), im = $('z-img'), w = im.offsetWidth * zs.sc, h = im.offsetHeight * zs.sc;
    zs.x = w <= st.width ? (st.width - w) / 2 : Math.min(0, Math.max(st.width - w, zs.x));
    zs.y = h <= st.height ? (st.height - h) / 2 : Math.min(0, Math.max(st.height - h, zs.y));
  }
  function zReset() { zs.sc = 1; zs.x = zs.y = 0; zs.pts = {}; var st = $('z-stage').getBoundingClientRect(), im = $('z-img'); zs.x = (st.width - im.offsetWidth) / 2; zs.y = (st.height - im.offsetHeight) / 2; zApply(); }
  function zZoomAt(cx, cy, ns) { ns = Math.max(1, Math.min(8, ns)); var k = ns / zs.sc; zs.x = cx - (cx - zs.x) * k; zs.y = cy - (cy - zs.y) * k; zs.sc = ns; if (ns === 1) { zReset(); return; } zClamp(); zApply(); }
  (function () {
    var st = $('z-stage');
    function pos(e) { var r = st.getBoundingClientRect(); return { x: e.clientX - r.left, y: e.clientY - r.top }; }
    function dist() { var k = Object.keys(zs.pts); if (k.length < 2) return 0; var a = zs.pts[k[0]], b = zs.pts[k[1]]; return Math.hypot(a.x - b.x, a.y - b.y); }
    st.addEventListener('pointerdown', function (e) { st.setPointerCapture(e.pointerId); zs.pts[e.pointerId] = pos(e); zs.mv = false; if (Object.keys(zs.pts).length === 2) { zs.d0 = dist(); zs.sc0 = zs.sc; } });
    st.addEventListener('pointermove', function (e) {
      if (!zs.pts[e.pointerId]) return; var p = pos(e), o = zs.pts[e.pointerId], n = Object.keys(zs.pts).length;
      if (n >= 2) { zs.pts[e.pointerId] = p; var d = dist(), k = Object.keys(zs.pts), a = zs.pts[k[0]], b = zs.pts[k[1]]; if (zs.d0 > 0) zZoomAt((a.x + b.x) / 2, (a.y + b.y) / 2, zs.sc0 * d / zs.d0); zs.mv = true; }
      else if (zs.sc > 1) { zs.x += p.x - o.x; zs.y += p.y - o.y; zs.pts[e.pointerId] = p; zClamp(); zApply(); if (Math.abs(p.x - o.x) + Math.abs(p.y - o.y) > 1) zs.mv = true; }
    });
    function up(e) {
      var had = zs.pts[e.pointerId], n = Object.keys(zs.pts).length; delete zs.pts[e.pointerId];
      if (had && n === 1 && !zs.mv) { var now = Date.now(); if (now - zs.last < 300) { zs.last = 0; var p = pos(e); zZoomAt(p.x, p.y, zs.sc > 1.01 ? 1 : 2.5); } else zs.last = now; }
    }
    st.addEventListener('pointerup', up); st.addEventListener('pointercancel', up);
  })();
  async function openZoom(m, from) {
    var ab = await S.getData(m.id); if (!ab) { toast('Contenuto non disponibile'); return; }
    zoomMsg = m; zoomFrom = from; if (zoomUrl) URL.revokeObjectURL(zoomUrl);
    zoomUrl = URL.createObjectURL(new Blob([ab], { type: 'image/jpeg' }));
    var who = m.dir === 'in' ? (m.from || '?') : ('a ' + (m.to === 'CQ' ? 'CQ' : (m.to || '?'))), bits = [dayLabel(m.ts) + ' ' + hhmm(m.ts), kb(m.size || ab.byteLength)];
    if (m.dir === 'in' && m.meta && m.meta.rung != null) bits.push('R' + m.meta.rung);
    $('z-name').textContent = who; $('z-sub').textContent = bits.join(' \u00b7 ');
    var im = $('z-img'); im.onload = function () { zReset(); }; im.src = zoomUrl; show('s-zoom');
  }
  function closeZoom() { if (zoomUrl) { URL.revokeObjectURL(zoomUrl); zoomUrl = null; } $('z-img').removeAttribute('src'); if (zoomFrom === 'files') { show('s-files'); } else { show('s-chat'); } }
  $('z-back').addEventListener('click', closeZoom);
  $('z-save').addEventListener('click', async function () { if (!zoomMsg) return; var ab = await S.getData(zoomMsg.id); if (ab) download(zoomMsg.name || ('immagine-' + zoomMsg.id + '.jpg'), 'image/jpeg', ab); });
  $('z-chat').addEventListener('click', function () { if (zoomMsg) { var c = zoomMsg.chat; closeZoom(); openChat(c); } });
  $('z-del').addEventListener('click', function () { if (!zoomMsg) return; var id = zoomMsg.id; confirmBox('Cancellare l\'immagine?', 'Si cancella solo dal telefono.', 'Cancella', async function () { await S.deleteMessage(id); closeZoom(); if (zoomFrom === 'files') await renderMedia(); else await renderChat(); }); });


  // ----- mappa (25/12/2026): SOLO i punti che la scheda ha trasmesso davvero (beacon a R10 o voce a R5, evento E_POSTX) + il punto GPS di adesso. Niente scia dei punti GPS del telefono.
  // Fondo neutro con griglia e scala: funziona senza Internet. Le stazioni ricevute si aggiungeranno qui (stazioni viste).
  var mapPts = [], mapStz = [], mapSel = -1, mapSelStz = null, mapView = null, mapLast = null, mapFollow = null, mapFree = null, mapAuto = null, mapDragged = false, mapPtr = {}, mapZoom = null, mapAdj = 0, mapMode = 'zona', mapPack = null, mapBg = '', mapNote = '', tileCache = {}, tileOk = 0, tileErr = 0, tileRaf = 0;
  try { var mm0 = localStorage.getItem('mapMode'); if (mm0 === 'osm' || mm0 === 'quad') mapMode = mm0; } catch (e) { /* senza memoria locale resta Quadrati */ }
  function parsePts(t) { return (t || '').split('\n').filter(Boolean).map(function (r) { var a = r.split(';'); return { ts: +a[0], kind: +a[1], gps: +a[2] === 1, lat: +a[3] / 1e7, lon: +a[4] / 1e7 }; }).filter(function (p) { return isFinite(p.lat) && isFinite(p.lon); }); }
  function parseViste(t) { return (t || '').split('\n').filter(Boolean).map(function (r) { var a = r.split(';'); return { call: a[0], lat: +a[1] / 1e7, lon: +a[2] / 1e7, gps: +a[3] === 1, ts: +a[4], kind: +a[5], rung: +a[6], rssi: +a[7], snr: +a[8], tsDir: +a[9], tsVia: +a[10] }; }).filter(function (p) { return isFinite(p.lat) && isFinite(p.lon); }); }
  // diretta = almeno una copia NON ripetuta sentita da poco (15 min prima dell'ultimo segnale); altrimenti si sente solo via nodo: vale la pena provare un collegamento diretto in voce standard
  // Etichette della mappa leggibili (25/12/2026, prova dell'autore): alone bianco intorno alle lettere e, se una scritta ne copre un'altra, si sposta sopra o sotto (le prime disegnate hanno la precedenza)
  var lblRects = [];
  function lbl(g, w, text, x, y) {
    var tw = g.measureText(text).width, ax = x + tw > w - 4 ? x - 22 - tw : x, by = y, cand = [0, 14, -14, 28, -28, 42, -42];
    for (var ci = 0; ci < cand.length; ci++) { var ry = y + cand[ci], hit = false; for (var ri = 0; ri < lblRects.length; ri++) { var r = lblRects[ri]; if (ax < r.x + r.w && ax + tw > r.x && ry - 11 < r.y + r.h && ry + 3 > r.y) { hit = true; break; } } if (!hit) { by = ry; break; } }
    lblRects.push({ x: ax, y: by - 11, w: tw, h: 14 });
    g.save(); g.textAlign = 'left'; g.lineJoin = 'round'; g.lineWidth = 4; g.strokeStyle = 'rgba(255,255,255,.95)'; g.strokeText(text, ax, by); g.fillText(text, ax, by); g.restore();
  }
  function miaSigla() { var c = (BT.ultimo().schedaCall || '').trim(); return c || 'tu'; }       // il nominativo della scheda collegata (era «tu ora»)
  function isDiretta(p) { return p.tsDir > 0 && p.tsDir >= p.ts - 15 * 60000; }
  function distM(a, b) { var R = 6371000, r = Math.PI / 180, dl = (b.lat - a.lat) * r, dn = (b.lon - a.lon) * r, x = Math.sin(dl / 2) * Math.sin(dl / 2) + Math.cos(a.lat * r) * Math.cos(b.lat * r) * Math.sin(dn / 2) * Math.sin(dn / 2); return 2 * R * Math.asin(Math.sqrt(x)); }
  function fmtD(m) { return m < 1000 ? Math.round(m) + ' m' : (m / 1000).toFixed(m < 10000 ? 1 : 0).replace('.', ',') + ' km'; }
  function ago(ts) { var s = Math.max(0, Math.round((Date.now() - ts) / 1000)); return s < 90 ? s + ' s fa' : s < 5400 ? Math.round(s / 60) + ' min fa' : Math.round(s / 3600) + ' h fa'; }
  function kindName(k) { return k === 1 ? 'voce a R5' : 'beacon a R10'; }
  // pacchetto di zona: si apre una volta (puo' essere grande) e resta in memoria finche' l'app e' aperta
  async function apriPacchetto() {
    if (mapPack || !window.VLZONA) return;
    var rec = null; try { rec = await window.VLZONA.load(); } catch (e) { rec = null; }
    if (!rec) return;
    try { mapPack = await window.VLZONA.open(rec.buf); } catch (e) { mapPack = null; toast('Mappa di zona non leggibile: ' + (e && e.message || e)); }
  }
  function statoZona() {
    var t = $('m-zst'); if (!t) return;
    if (!mapPack) { t.textContent = 'Nessuna mappa di zona: senza, quadrati (o Internet)'; return; }
    var b = mapPack.bounds; t.textContent = 'Zona: ' + mapPack.name + ' \u00b7 ' + (mapPack.bytes / 1e6).toFixed(0) + ' MB' + (b ? ' \u00b7 zoom ' + mapPack.minzoom + '-' + mapPack.maxzoom : '');
  }
  async function caricaPacchetto(file) {
    toast('Carico la mappa di zona...'); var buf = await file.arrayBuffer(), pk;
    try { pk = await window.VLZONA.open(buf); } catch (e) { toast('Non e\' un pacchetto di mappe valido: ' + (e && e.message || e)); return; }
    await window.VLZONA.save(file.name, buf); mapPack = pk; tileCache = {}; statoZona(); toast('Mappa di zona caricata: ' + pk.name); if ($('s-map').classList.contains('on')) renderMap();
  }
  $('m-zbtn').addEventListener('click', function () {
    var body = el('div'), msg = el('div', 'muted', mapPack ? 'Zona caricata: ' + mapPack.name + '. Si usa da sola, senza Internet, finche\' i punti stanno nella zona.' : 'Un pacchetto di mappe (.mbtiles) della tua zona, fatto sul PC con tools/tessere_zona.py (docs/mappa-pacchetto-zona.md). Si carica una volta e funziona senza Internet.');
    body.appendChild(msg);
    var ld = el('div', 'mi tasto', mapPack ? 'Carica un altro pacchetto...' : 'Carica un pacchetto dal telefono...'); ld.addEventListener('click', function () { closeModal(); $('m-pack').click(); }); body.appendChild(ld);
    if (mapPack) { var rm = el('div', 'mi bad', 'Togli la mappa di zona'); rm.addEventListener('click', async function () { closeModal(); await window.VLZONA.remove(); mapPack = null; tileCache = {}; statoZona(); renderMap(); }); body.appendChild(rm); }
    modal('Mappa di zona', body, [{ label: 'Chiudi' }]);
  });
  $('m-pack').addEventListener('change', function () { var f = this.files && this.files[0]; this.value = ''; if (f) caricaPacchetto(f); });
  // ----- mappa INTERNET = copia della mappa del reflector (25/12/2026): nodi (frequenza, posizione), stazioni con le tracce, collegamenti in voce diretta, da /status.json. Solo con la mappa «Internet» scelta e con rete;
  // la lettura la fa la parte Android (nessun CORS sulla porta pubblica). Quello che il reflector sa e la scheda non ha sentito via radio e' in un colore diverso.
  var reflData = null, reflAt = 0, reflErr = '', reflBusy = false, mapEmpty = '', mapAny = null;
  // TEMPO DI VISUALIZZAZIONE DELLE TRACCE (25/12/2026, come il menu «Tracce» della mappa del reflector): 15 min, 1 ora, 6 ore, sempre. Vale per i punti trasmessi dalla scheda e per le tracce del reflector.
  var traceWin = 0; try { var tw0 = localStorage.getItem('mapTrace'); if (['900000', '3600000', '21600000'].indexOf(tw0) >= 0) traceWin = +tw0; } catch (e) { /* di base: sempre */ }
  function intervalloTxt() { return traceWin === 900000 ? 'negli ultimi 15 min' : traceWin === 3600000 ? 'nell\'ultima ora' : traceWin === 21600000 ? 'nelle ultime 6 ore' : ''; }
  function reflStzVisibili() { return reflData ? reflData.stz.filter(function (s) { return inFinestraEta(s.ageS, reflData.ts); }) : []; }
  function inFinestra(tsMs) { return !traceWin || Date.now() - tsMs <= traceWin; }
  function inFinestraEta(ageS, t0) { return !traceWin || ageS * 1000 + (Date.now() - t0) <= traceWin; }
  $('m-trace').value = String(traceWin);
  $('m-trace').addEventListener('change', function () { traceWin = +this.value; try { localStorage.setItem('mapTrace', String(traceWin)); } catch (e) { /* senza memoria */ } if ($('s-map').classList.contains('on')) renderMap(); });
  function reflBase() { try { return localStorage.getItem('reflBase') || ''; } catch (e) { return ''; } }
  function parseRefl(txt) {
    var j = JSON.parse(txt), nodes = [], stz = [], links = [];
    (j.clients || []).forEach(function (c) { if (c.lat != null && c.lon != null) nodes.push({ call: c.call, lat: c.lat, lon: c.lon, khz: c.freqKhz || 0, v3: !!c.v3 }); });
    var tr = j.tracks || {};
    Object.keys(tr).forEach(function (k) { var a = tr[k]; if (!a || !a.length) return; var p = a[a.length - 1]; stz.push({ call: k, lat: p[0], lon: p[1], ageS: p[2], track: a.map(function (q) { return { lat: q[0], lon: q[1], ageS: q[2] }; }) }); });
    (j.links || []).forEach(function (l) { links.push({ a: l.a, b: l.b, ageS: l.age }); });
    return { ts: Date.now(), nome: (j.reflector && j.reflector.name) || '', nodes: nodes, stz: stz, links: links, pts: nodes.concat(stz) };
  }
  function reflRefresh(force) {
    if (!BT || mapMode !== 'osm' || reflBusy || navigator.onLine === false) return;
    if (!force && Date.now() - reflAt < 60000) return;
    reflAt = Date.now(); reflBusy = true;
    BT.reflStato(window.VLREFL.statusUrl(reflBase())).then(function (t) { reflData = parseRefl(t); reflErr = ''; }, function (e) { reflErr = String(e && e.message || e); }).then(function () { reflBusy = false; if ($('s-map').classList.contains('on')) renderMap(); });       // anche l'intestazione parla del reflector: si rifa tutto
  }
  setInterval(function () { if ($('s-map').classList.contains('on')) reflRefresh(false); }, 20000);
  function reflDlg() {
    var body = el('div'), inp = document.createElement('input');
    inp.value = reflBase(); inp.placeholder = window.VLREFL.base + '/mappa'; inp.autocapitalize = 'off'; inp.spellcheck = false;
    body.appendChild(el('div', 'muted', 'Indirizzo della mappa pubblica del reflector. Serve solo per la mappa «Internet»: l\'app lo legge ogni minuto circa, se c\'e\' rete. Vuoto = ' + window.VLREFL.base + '/mappa'));
    body.appendChild(inp);
    modal('Reflector (mappa Internet)', body, [{ label: 'Chiudi' }, { label: 'Salva', cls: 'p', fn: function () { try { var v = inp.value.trim(); if (v) localStorage.setItem('reflBase', v); else localStorage.removeItem('reflBase'); } catch (e) { /* senza memoria */ } reflData = null; reflAt = 0; reflRefresh(true); toast('Indirizzo salvato'); } }]);
  }
  async function openMap() { show('s-map'); reflRefresh(false); if (tileErr >= 3 && tileOk === 0 && navigator.onLine !== false) tileErr = 0; await apriPacchetto(); statoZona(); await renderMap(); }
  async function renderMap() {
    var mio = ++renderMap.seq, u = BT.ultimo(), pts = parsePts(await BT.puntiTx()), stz = parseViste(await BT.viste());
    if (mio !== renderMap.seq) return;                                   // e' partito un ridisegno piu' recente: questo risultato e' vecchio
    mapAny = pts.length ? pts[pts.length - 1] : stz.length ? stz[0] : null;
    var nTutti = pts.length, nStzTutte = stz.length; pts = pts.filter(function (p) { return inFinestra(p.ts); }); stz = stz.filter(function (p) { return inFinestra(p.ts); });         // anche le stazioni SENTITE: l'ultimo segnale dev'essere dentro l'intervallo «Tracce» (prova dell'autore: IZ5FSN sentita 18 ore prima restava sulla mappa con 15 min)
    mapPts = pts; mapStz = stz; u = BT.ultimo();
    var now = (u.lat != null && u.lon != null) ? { lat: u.lat, lon: u.lon, etaS: u.latEtaS | 0 } : null, last = mapPts[mapPts.length - 1] || null;
    var inet = mapMode === 'osm';                                                                // mappa INTERNET (25/12/2026, prova dell'autore): l'intestazione descrive quello che si VEDE (il reflector), la radio sta in una riga a parte
    $('m-sum').textContent = inet ? (reflData ? reflData.nodes.length + ' nodi \u00b7 ' + reflStzVisibili().length + ' stazioni' : reflErr ? 'non raggiungibile' : 'cerco...') : mapPts.length + ' punti \u00b7 ' + mapStz.length + ' stazioni'; $('m-trace-n').textContent = traceWin && (nTutti > mapPts.length || nStzTutte > mapStz.length) ? [nTutti > mapPts.length ? (nTutti - mapPts.length) + ' punti' : '', nStzTutte > mapStz.length ? (nStzTutte - mapStz.length) + (nStzTutte - mapStz.length === 1 ? ' stazione' : ' stazioni') : ''].filter(Boolean).join(' e ') + ' nascosti' : '';
    var info = $('m-info'); info.textContent = '';
    var iv = intervalloTxt(), pre = inet ? 'La tua scheda: ' : '';
    if (inet) {                                                                                  // prima quello che mostra la mappa: i dati del reflector
      if (reflData) { info.appendChild(el('b', '', 'Reflector ' + hhmm(reflData.ts) + ': ' + reflData.nodes.length + ' nodi \u00b7 ' + reflStzVisibili().length + ' stazioni' + (iv ? ' ' + iv : ''))); }
      else info.appendChild(el('b', '', reflErr ? 'Reflector non raggiungibile: ' + reflErr : 'Cerco i dati del reflector...'));
    }
    if (last) {
      if (!inet) info.appendChild(el('b', '', 'Ultimo punto trasmesso: ' + hhmm(last.ts) + ' \u00b7 ' + kindName(last.kind)));
      info.appendChild(el(inet ? 'div' : 'small', inet ? 'muted' : '', (inet ? pre + 'ultimo punto trasmesso ' + hhmm(last.ts) + ' \u00b7 ' + kindName(last.kind) + ' \u00b7 ' : '') + ago(last.ts) + (last.gps ? ' \u00b7 posizione GPS' : ' \u00b7 solo locatore (centro del quadrato)') + (now ? ' \u00b7 da dove sei ora: ' + fmtD(distM(last, now)) : '')));
    } else if (nTutti) info.appendChild(el(inet ? 'div' : 'small', inet ? 'muted' : '', (inet ? 'La tua scheda: nessun punto ' : 'Nessun punto trasmesso ') + (iv || 'nell\'intervallo scelto') + ' (' + nTutti + ' piu\' vecchi: cambia «Tracce»)'));
    else info.appendChild(el(inet ? 'div' : 'small', inet ? 'muted' : '', (inet ? 'La tua scheda: nessun punto trasmesso finora. ' : 'Nessun punto trasmesso finora. ') + 'Compaiono qui quando la scheda manda il beacon di posizione (R10) o parla in voce (R5).' + (now ? '' : ' Il telefono non ha ancora una posizione GPS.')));
    mapEmpty = nTutti && !mapPts.length ? 'Nessun punto ' + (iv || 'nell\'intervallo scelto') : '';
    drawMap(now, last);
  }
  renderMap.seq = 0;
  function drawMap(now, last) {
    mapLast = [now, last]; lblRects = [];     var cv = $('m-cv'), w = cv.clientWidth || 320, h = cv.clientHeight || 360, dpr = window.devicePixelRatio || 1; cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr);
    var g = cv.getContext('2d'); g.setTransform(dpr, 0, 0, dpr, 0, 0); g.fillStyle = '#eef2ee'; g.fillRect(0, 0, w, h);
    var all = mapPts.concat(mapStz); if (now) all.push(now); if (mapMode === 'osm' && reflData) all = all.concat(reflData.pts); var fb = null;
    if (!all.length) {                                                                             // LA MAPPA SI VEDE SEMPRE (richiesta dell'autore 25/12/2026: senza punti sembrava rotta): centrata sul GPS del telefono (gia' in `now`), altrimenti sul locatore impostato, sull'ultimo punto noto (anche fuori dall'intervallo «Tracce») o sull'Italia
      var ul = BT.ultimo(), pl = ul && ul.posLoc ? locToLatLon(ul.posLoc) : null;
      fb = pl ? { lat: pl.lat, lon: pl.lon, msg: 'Senza GPS: mappa centrata sul locatore ' + ul.posLoc.toUpperCase() } : mapAny ? { lat: mapAny.lat, lon: mapAny.lon, msg: 'Senza GPS: mappa centrata sull\'ultimo punto noto' } : { lat: 42.5, lon: 12.5, big: true, msg: 'Nessuna posizione: accendi il GPS del telefono' };
      all = [fb];
    }
    var la0 = Math.min.apply(null, all.map(function (p) { return p.lat; })), la1 = Math.max.apply(null, all.map(function (p) { return p.lat; })), lo0 = Math.min.apply(null, all.map(function (p) { return p.lon; })), lo1 = Math.max.apply(null, all.map(function (p) { return p.lon; }));
    var cl = (la0 + la1) / 2, kx = Math.cos(cl * Math.PI / 180), minSp = fb && fb.big ? 7 : all.length <= 1 ? 0.045 : 0.0015, spanY = Math.max(la1 - la0, minSp), spanX = Math.max((lo1 - lo0) * kx, minSp), pad = 34;
    var sc = Math.min((w - 2 * pad) / spanX, (h - 2 * pad) / spanY), cx = (lo0 + lo1) / 2, cy = (la0 + la1) / 2, fol = null;
    mapAuto = { lat: cy, lon: cx };
    // SEGUI: con un nominativo scelto (o la propria scheda) la mappa resta CENTRATA su di lui, come quella del reflector, con lo zoom di quando e' stato scelto (+ e - per cambiarlo); «Tutto» torna alla vista che li contiene tutti
    if (mapFollow) { fol = mapFollow === 'me' ? now : mapStz.filter(function (x) { return x.call === mapFollow; })[0]; if (!fol) mapFollow = null; }
    if (!fol && mapFree) fol = mapFree;       // vista libera: zoom e spostamento a mano (pizzico, trascinamento, + e -)
    if (fol) { cx = fol.lon; cy = fol.lat; kx = Math.cos(cy * Math.PI / 180); if (mapZoom) sc = mapZoom.sc * Math.pow(2, mapAdj); } else { mapZoom = null; mapAdj = 0; }
    // SFONDO (decisione dell'autore 25/12/2026): predefinito la MAPPA DI ZONA offline (pacchetto MBTiles OpenStreetMap caricato sul telefono); fuori zona o senza pacchetto, tessere OpenStreetMap
    // da Internet se c'e' rete; senza rete (o se l'utente sceglie «Quadrati») i quadrati su fondo neutro. «Internet» e «Quadrati» si possono anche scegliere a mano.
    var wxf = function (lon, z) { return (lon + 180) / 360 * 256 * Math.pow(2, z); }, wyf = function (lat, z) { var f = lat * Math.PI / 180; return (1 - Math.log(Math.tan(f) + 1 / Math.cos(f)) / Math.PI) / 2 * 256 * Math.pow(2, z); };
    var fz = 18; for (; fz > 2; fz--) { if (Math.abs(wxf(lo1, fz) - wxf(lo0, fz)) <= w - 2 * pad && Math.abs(wyf(la0, fz) - wyf(la1, fz)) <= h - 2 * pad) break; }
    if (fol) { if (!mapZoom) mapZoom = { sc: sc, fz: fz }; fz = Math.max(3, Math.min(18, mapZoom.fz + mapAdj)); }
    var bg = mapMode === 'quad' ? 'quad' : mapMode === 'osm' ? 'osm' : 'zona', note = '', oz = fz;
    if (bg === 'zona') {
      var pk = mapPack, cov = !!pk && (!pk.bounds || (fol ? (cx >= pk.bounds[0] && cx <= pk.bounds[2] && cy >= pk.bounds[1] && cy <= pk.bounds[3]) : (lo0 >= pk.bounds[0] && lo1 <= pk.bounds[2] && la0 >= pk.bounds[1] && la1 <= pk.bounds[3]))) && fz >= pk.minzoom;
      if (cov) oz = Math.min(fz, pk.maxzoom);
      else { var osmDead = tileErr >= 3 && tileOk === 0; bg = (navigator.onLine !== false && !!window.VLOSM && !osmDead) ? 'osm' : 'quad'; note = (pk ? 'Fuori dalla zona caricata' : 'Nessuna mappa di zona') + ': ' + (bg === 'osm' ? 'sfondo da Internet' : (osmDead ? 'senza Internet, quadrati' : 'quadrati')); }
    }
    if (fb && !note) note = fb.msg;                                                              // la mappa dice perche' e' centrata li'
    mapBg = bg; mapNote = note;
    function px(p) { return [w / 2 + (p.lon - cx) * kx * sc, h / 2 - (p.lat - cy) * sc]; }
    var osm = bg !== 'quad';
    if (osm) {                                                                                   // proiezione Web Mercator a zoom intero (tessere da 256 px)
      if (bg === 'osm') oz = fz;
      var ocx = wxf(cx, oz), ocy = wyf(cy, oz);
      px = function (p) { return [w / 2 + wxf(p.lon, oz) - ocx, h / 2 + wyf(p.lat, oz) - ocy]; };
      var tz = Math.floor(oz + 1e-6), ts = 256 * Math.pow(2, oz - tz);                          // SCALINI DI ZOOM PIU' FINI (25/12/2026): le tessere sono a zoom intero (tz) e si disegnano ingrandite di 2^(oz - tz): un quarto di livello alla volta
      var X0 = ocx - w / 2, Y0 = ocy - h / 2, nT = Math.pow(2, tz), anyT = false, redraw = function () { if (!tileRaf) tileRaf = requestAnimationFrame(function () { tileRaf = 0; if (mapLast && $('s-map').classList.contains('on')) drawMap(mapLast[0], mapLast[1]); }); };
      g.fillStyle = '#e5e3df'; g.fillRect(0, 0, w, h);
      for (var ty = Math.floor(Y0 / ts); ty <= Math.floor((Y0 + h) / ts); ty++) for (var tx = Math.floor(X0 / ts); tx <= Math.floor((X0 + w) / ts); tx++) {
        if (ty < 0 || ty >= nT) continue; var txw = ((tx % nT) + nT) % nT, key = bg + tz + '/' + txw + '/' + ty, im = tileCache[key];
        if (im === undefined) {
          if (bg === 'zona') { var dat = mapPack.tile(tz, txw, ty); if (dat) { im = new Image(); (function (ii, u) { ii.onload = function () { URL.revokeObjectURL(u); redraw(); }; ii.onerror = function () { URL.revokeObjectURL(u); }; })(im, im.src = URL.createObjectURL(new Blob([dat], { type: mapPack.mime }))); } else im = null; }
          else { im = new Image(); im.onload = function () { tileOk++; redraw(); }; im.onerror = function () { tileErr++; }; im.src = window.VLOSM.url(tz, txw, ty); }
          tileCache[key] = im; var ks = Object.keys(tileCache); if (ks.length > 300) delete tileCache[ks[0]];
        }
        if (im && im.complete && im.naturalWidth) { g.drawImage(im, tx * ts - X0, ty * ts - Y0, ts + 0.5, ts + 0.5); anyT = true; }
      }
      if (bg === 'osm' && !anyT && tileErr >= 2 && tileOk === 0) { note = 'Sfondo OpenStreetMap non disponibile senza Internet: usa «Quadrati»'; }
      g.fillStyle = 'rgba(255,255,255,.8)'; g.fillRect(w - 112, h - 15, 112, 15); g.fillStyle = '#333'; g.font = '10px sans-serif'; g.textAlign = 'right'; g.fillText(window.VLOSM ? window.VLOSM.attribution : '\u00a9 OpenStreetMap', w - 4, h - 4);
    }
    if (note) { g.fillStyle = 'rgba(255,255,255,.88)'; g.fillRect(0, 0, w, 22); g.fillStyle = bg === 'quad' ? '#7a4f00' : '#345'; g.font = '12px sans-serif'; g.textAlign = 'center'; g.fillText(note, w / 2, 15); }
    mapView = { px: px, inv: osm ? function (x, y) { var X = ocx + x - w / 2, Y = ocy + y - h / 2, n2 = 256 * Math.pow(2, oz); return { lon: X / n2 * 360 - 180, lat: Math.atan(Math.sinh(Math.PI * (1 - 2 * Y / n2))) * 180 / Math.PI }; } : function (x, y) { return { lon: cx + (x - w / 2) / (kx * sc), lat: cy - (y - h / 2) / sc }; } };
    var locGrid = !osm;
    if (locGrid) {                                                                               // QUADRATI (25/12/2026): scacchiera dei locatori Maidenhead con il locatore scritto al centro di ogni quadrato (6 caratteri, JN53KT), cosi' anche senza mappa l'operatore sa dire dove si trova
      var lv = [{ dl: 20, dh: 10, n: 2 }, { dl: 2, dh: 1, n: 4 }, { dl: 2 / 24, dh: 1 / 24, n: 6 }], L = lv[0];
      for (var q = 2; q >= 0; q--) { if (lv[q].dl * kx * sc >= 58) { L = lv[q]; break; } }
      var i0 = Math.floor((cx - w / 2 / sc / kx + 180) / L.dl), i1 = Math.floor((cx + w / 2 / sc / kx + 180) / L.dl), j0 = Math.floor((cy - h / 2 / sc + 90) / L.dh), j1 = Math.floor((cy + h / 2 / sc + 90) / L.dh);
      var cwp = L.dl * kx * sc, chp = L.dh * sc, fs = Math.max(9, Math.min(28, cwp / (L.n === 6 ? 4.6 : L.n === 4 ? 3.2 : 2.4), chp * 0.6)), primo = '';
      if (i1 - i0 < 80 && j1 - j0 < 80) {
        g.textAlign = 'center'; g.textBaseline = 'middle';
        for (var jj = j0; jj <= j1; jj++) for (var ii = i0; ii <= i1; ii++) {
          var lo0c = ii * L.dl - 180, la0c = jj * L.dh - 90, x0 = w / 2 + (lo0c - cx) * kx * sc, y1 = h / 2 - (la0c - cy) * sc;
          g.fillStyle = ((ii + jj) & 1) ? '#e1ecdc' : '#f5f0da'; g.fillRect(x0, y1 - chp, cwp + 0.6, chp + 0.6);
          var vx0 = Math.max(x0, 0), vx1 = Math.min(x0 + cwp, w), vy0 = Math.max(y1 - chp, 0), vy1 = Math.min(y1, h);              // la parte del quadrato che si vede: la scritta sta al centro di quella (con lo zoom stretto il quadrato e' piu' grande dello schermo)
          if (vx1 - vx0 > 40 && vy1 - vy0 > 16 && la0c > -90 && la0c < 90) { var lc = latLonToLoc(la0c + L.dh / 2, lo0c + L.dl / 2).slice(0, L.n); if (!primo) primo = lc; g.fillStyle = '#3f564a'; g.font = 'bold ' + fs + 'px sans-serif'; g.fillText(lc, (vx0 + vx1) / 2, (vy0 + vy1) / 2); }
        }
        g.textBaseline = 'alphabetic';
      }
      g.canvas.dataset.loc = L.n + ':' + primo;
      if (note) { g.fillStyle = 'rgba(255,255,255,.92)'; g.fillRect(0, 0, w, 22); g.fillStyle = '#7a4f00'; g.font = '12px sans-serif'; g.textAlign = 'center'; g.fillText(note, w / 2, 15); }       // la scritta sta SOPRA i quadrati (prima ci finiva sotto e non si leggeva)
    }
    // griglia: passo "tondo" in metri
    var mPerPx = osm ? 156543.03 * Math.cos(cy * Math.PI / 180) / Math.pow(2, oz) : 111320 / sc, steps = [10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000], st = steps[0]; for (var i = 0; i < steps.length; i++) { st = steps[i]; if (st / mPerPx >= 50) break; }
    g.canvas.dataset.mpp = String(Math.round(mPerPx * 100) / 100);       // metri per pixel (per le prove)
    var dg = st / 111320; g.strokeStyle = '#d5ddd5'; g.lineWidth = 1; g.beginPath(); if (!osm && !locGrid) {
    for (var la = Math.floor((cy - h / 2 / sc) / dg) * dg; la < cy + h / 2 / sc; la += dg) { var y = h / 2 - (la - cy) * sc; g.moveTo(0, y); g.lineTo(w, y); }
    for (var lo = Math.floor((cx - w / 2 / sc / kx) / (dg / kx)) * (dg / kx); lo < cx + w / 2 / sc / kx; lo += dg / kx) { var x = w / 2 + (lo - cx) * kx * sc; g.moveTo(x, 0); g.lineTo(x, h); }
    } g.stroke();
    g.fillStyle = osm ? '#123' : '#345'; g.font = '11px sans-serif'; g.textAlign = 'left'; var bw = st / mPerPx; g.fillRect(10, h - 16, bw, 3); g.fillText(fmtD(st), 10, h - 22); g.textAlign = 'right'; g.fillText('N \u2191', w - 10, 16);
    if (mapMode === 'osm' && bg === 'osm') {                                                      // INTERNET: quello che sa il reflector (colori diversi da quello che ha sentito la scheda)
      var heard = {}; mapStz.forEach(function (p) { heard[p.call] = 1; });
      var lastOf = {};
      if (reflData) {
        var stzV = reflData.stz.filter(function (s) { return inFinestraEta(s.ageS, reflData.ts); });
        stzV.forEach(function (s) { lastOf[s.call] = s; var trk = s.track.filter(function (p3) { return inFinestraEta(p3.ageS, reflData.ts); }); if (trk.length > 1) { g.strokeStyle = 'rgba(13,148,136,.5)'; g.lineWidth = 2; g.beginPath(); trk.forEach(function (p2, i) { var q2 = px(p2); if (i) g.lineTo(q2[0], q2[1]); else g.moveTo(q2[0], q2[1]); }); g.stroke(); } });
        g.setLineDash([6, 5]); g.strokeStyle = '#7c3aed'; g.lineWidth = 2;
        reflData.links.forEach(function (l) { var A = lastOf[l.a], B = lastOf[l.b]; if (!A || !B) return; var qa = px(A), qb = px(B); g.beginPath(); g.moveTo(qa[0], qa[1]); g.lineTo(qb[0], qb[1]); g.stroke(); });
        g.setLineDash([]);
        stzV.forEach(function (s) { if (heard[s.call]) return; var q = px(s); g.beginPath(); g.arc(q[0], q[1], 6, 0, 7); g.fillStyle = '#0d9488'; g.fill(); g.lineWidth = 2; g.strokeStyle = '#fff'; g.stroke(); });
        reflData.nodes.forEach(function (n) { var q = px(n); g.save(); g.translate(q[0], q[1]); g.rotate(Math.PI / 4); g.fillStyle = n.v3 ? '#f97316' : '#6b7280'; g.fillRect(-7, -7, 14, 14); g.lineWidth = 2; g.strokeStyle = '#fff'; g.strokeRect(-7, -7, 14, 14); g.restore(); });
        reflData.nodes.forEach(function (n) { var q = px(n); g.fillStyle = n.v3 ? '#9a3412' : '#374151'; g.font = 'bold 13px sans-serif'; g.textAlign = 'left'; lbl(g, w, n.call + (n.khz ? ' ' + (n.khz / 1000).toFixed(3) : ''), q[0] + 12, q[1] - 6); });
        stzV.forEach(function (s) { if (heard[s.call]) return; var q = px(s); g.fillStyle = '#0f766e'; g.font = 'bold 12px sans-serif'; g.textAlign = 'left'; lbl(g, w, s.call, q[0] + 10, q[1] + 4); });
        g.canvas.dataset.refl = reflData.nodes.length + ':' + reflData.stz.length + ':' + reflData.links.length;
      }
      var nt = reflErr ? 'Internet: reflector non raggiungibile (' + reflErr + ')' : reflData ? 'Dati dal reflector (Internet), non dalla radio \u00b7 ' + hhmm(reflData.ts) : 'Internet: cerco i dati del reflector...';
      if (!note) { g.fillStyle = 'rgba(255,255,255,.88)'; g.fillRect(0, 0, w, 22); g.fillStyle = reflErr ? '#9a3412' : '#345'; g.font = '12px sans-serif'; g.textAlign = 'center'; g.fillText(nt, w / 2, 15); }
    }
    mapStz.forEach(function (p) { var q = px(p), d = isDiretta(p); g.beginPath(); g.rect(q[0] - 6, q[1] - 6, 12, 12); if (d) { g.fillStyle = '#7c3aed'; g.fill(); } else { g.fillStyle = '#fff'; g.fill(); g.lineWidth = 2.5; g.strokeStyle = '#6b7280'; g.stroke(); } g.fillStyle = d ? '#4c1d95' : '#4b5563'; g.font = '11px sans-serif'; g.textAlign = 'left'; lbl(g, w, p.call, q[0] + 9, q[1] + 4); if (p === mapSelStz) { g.lineWidth = 2; g.strokeStyle = '#000'; g.strokeRect(q[0] - 9, q[1] - 9, 18, 18); } });
    // traccia: solo punti trasmessi, collegati nell'ordine, piu' vecchi piu' chiari
    if (mapPts.length > 1) { g.strokeStyle = 'rgba(30,90,170,.45)'; g.lineWidth = 2; g.beginPath(); mapPts.forEach(function (p, i) { var q = px(p); if (i) g.lineTo(q[0], q[1]); else g.moveTo(q[0], q[1]); }); g.stroke(); }
    mapPts.forEach(function (p, i) { var q = px(p), isLast = last && p === last, rr = isLast ? 8 : 5; g.beginPath(); g.arc(q[0], q[1], rr, 0, 7); g.fillStyle = p.kind === 1 ? '#c2410c' : '#1d4ed8'; g.globalAlpha = isLast ? 1 : 0.35 + 0.5 * (i + 1) / mapPts.length; g.fill(); g.globalAlpha = 1; if (i === mapSel) { g.lineWidth = 2; g.strokeStyle = '#000'; g.stroke(); } });
    if (last) { var ql = px(last); g.fillStyle = '#123'; g.font = 'bold 12px sans-serif'; g.textAlign = 'left'; lbl(g, w, hhmm(last.ts), ql[0] + 11, ql[1] - 8); }
    if (now) { var qn = px(now); g.beginPath(); g.arc(qn[0], qn[1], 9, 0, 7); g.lineWidth = 3; g.strokeStyle = '#16a34a'; g.stroke(); g.beginPath(); g.arc(qn[0], qn[1], 3, 0, 7); g.fillStyle = '#16a34a'; g.fill(); g.fillStyle = '#166534'; g.font = 'bold 12px sans-serif'; g.textAlign = 'left'; lbl(g, w, miaSigla(), qn[0] + 12, qn[1] + 14); }
    var lg = $('m-leg'); lg.textContent = ''; if (mapMode === 'osm' && bg === 'osm' && reflData) { lg.appendChild(el('span', 'k6', '\u25c6 nodo V3')); lg.appendChild(el('span', 'k7', '\u25c6 nodo v2')); lg.appendChild(el('span', 'k8', '\u25cf dal reflector')); } lg.appendChild(el('span', 'k1', '\u25cf beacon R10')); lg.appendChild(el('span', 'k2', '\u25cf voce R5')); lg.appendChild(el('span', 'k3', '\u25ef ' + miaSigla())); lg.appendChild(el('span', 'k4', '\u25a0 diretta')); lg.appendChild(el('span', 'k5', '\u25a1 solo via nodo'));
    var ct = el('span', 'mctl'), vistaLibera = !!(mapFollow || mapFree);
    function cbtn(t, fn, off) { var b = el('button', '', t); b.type = 'button'; b.disabled = !!off; b.addEventListener('click', fn); ct.appendChild(b); }
    cbtn('\u2212', function () { zoomBy(-0.25); }); cbtn('+', function () { zoomBy(0.25); });
    cbtn('Tutto', function () { mapFollow = null; mapFree = null; mapSelStz = null; renderMap(); }, !vistaLibera); var cs = $('m-ctl'); cs.textContent = ''; cs.appendChild(ct);
  }
  (function () {                                                       // trascinamento con un dito, pizzico con due
    var cv = $('m-cv'), pan = null, pinch0 = 0, pinchDone = 0, raf = 0;       // pizzico: pinchDone = quarti di livello gia' applicati dall'inizio del gesto
    function dist() { var k = Object.keys(mapPtr); if (k.length < 2) return 0; var a = mapPtr[k[0]], b = mapPtr[k[1]]; return Math.hypot(a.x - b.x, a.y - b.y); }
    cv.addEventListener('pointerdown', function (e) {
      try { cv.setPointerCapture(e.pointerId); } catch (x) { /* puntatore non piu' attivo */ } mapPtr[e.pointerId] = { x: e.clientX, y: e.clientY }; mapDragged = false;
      if (Object.keys(mapPtr).length === 2) { pinch0 = dist(); pinchDone = 0; pan = null; return; }
      if (!mapView) return; if (!mapFollow && !mapFree && mapAuto) { mapFree = { lat: mapAuto.lat, lon: mapAuto.lon }; mapZoom = null; mapAdj = 0; redrawMap(); }
      pan = { x: e.clientX, y: e.clientY, inv: mapView.inv, w: cv.clientWidth, h: cv.clientHeight, c: mapFollow ? mapFollow : null };
    });
    cv.addEventListener('pointermove', function (e) {
      if (!mapPtr[e.pointerId]) return; mapPtr[e.pointerId] = { x: e.clientX, y: e.clientY };
      if (Object.keys(mapPtr).length === 2 && pinch0 > 0) {        // PIZZICO IN DIRETTA (25/12/2026): lo zoom segue le dita a scalini di un quarto di livello, gli stessi dei tasti + e −, senza saltare
        mapDragged = true; var tgt = Math.round(Math.log2(Math.max(0.1, dist()) / pinch0) * 4) / 4, dlt = tgt - pinchDone;
        if (dlt) { pinchDone = tgt; zoomBy(dlt); }
        return;
      }
      if (pan && Object.keys(mapPtr).length === 1) {
        var dx = e.clientX - pan.x, dy = e.clientY - pan.y; if (Math.abs(dx) + Math.abs(dy) < 8 && !mapDragged) return; mapDragged = true;
        var p = pan.inv(pan.w / 2 - dx, pan.h / 2 - dy); mapFollow = null; mapFree = { lat: p.lat, lon: p.lon };
        if (!raf) raf = requestAnimationFrame(function () { raf = 0; redrawMap(); });
      }
    });
    function su(e) {
      var era2 = Object.keys(mapPtr).length === 2; delete mapPtr[e.pointerId];
      if (era2 && pinch0 > 0) { mapDragged = true; pinch0 = 0; pinchDone = 0; }                 // lo zoom e' gia' stato applicato mentre le dita si muovevano
      if (!Object.keys(mapPtr).length) pan = null;
    }
    cv.addEventListener('pointerup', su); cv.addEventListener('pointercancel', su);
  })();
  $('m-cv').addEventListener('click', function (e) {
    if (mapDragged) { mapDragged = false; return; }
    if (!mapView) return; var r = $('m-cv').getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top, best = -1, bs = null, bd = 28 * 28, u = BT.ultimo();
    mapStz.forEach(function (p) { var q = mapView.px(p), d = (q[0] - x) * (q[0] - x) + (q[1] - y) * (q[1] - y); if (d < bd) { bd = d; bs = p; best = -1; } });
    if (!bs) mapPts.forEach(function (p, i) { var q = mapView.px(p), d = (q[0] - x) * (q[0] - x) + (q[1] - y) * (q[1] - y); if (d < bd) { bd = d; best = i; } });
    var nowP = (u.lat != null && u.lon != null) ? { lat: u.lat, lon: u.lon } : null, mioQ = nowP && mapView.px(nowP), mio = mioQ && (mioQ[0] - x) * (mioQ[0] - x) + (mioQ[1] - y) * (mioQ[1] - y) < 28 * 28;
    if (bs) { mapFree = null; if (mapFollow !== bs.call) { mapFollow = bs.call; mapZoom = null; mapAdj = 0; } } else if (mio && !bs) { if (mapFollow !== 'me') { mapFollow = 'me'; mapZoom = null; mapAdj = 0; } }
    mapSel = best; mapSelStz = bs; var info = $('m-info'); info.textContent = '';
    var now = (u.lat != null && u.lon != null) ? { lat: u.lat, lon: u.lon } : null;
    if (bs) {
      var dir = isDiretta(bs);
      info.appendChild(el('b', '', bs.call + ' \u00b7 ' + (dir ? 'sentita direttamente' : 'sentita SOLO via nodo')));
      info.appendChild(el('small', '', 'ultimo segnale ' + ago(bs.ts) + ' (' + hhmm(bs.ts) + ') \u00b7 ' + (bs.kind === 1 ? 'voce R5' : 'beacon R10') + (bs.rssi || bs.snr ? ' \u00b7 RSSI ' + bs.rssi + ' dBm \u00b7 SNR ' + bs.snr : '') + (now ? ' \u00b7 distanza ' + fmtD(distM(bs, now)) : '')));
      if (!dir) info.appendChild(el('small', '', 'Arriva ripetuta da un nodo: non e\' detto che ci sia un collegamento diretto in voce standard.'));
      var wr = el('button', 'lnk', 'Scrivi a ' + bs.call); wr.type = 'button'; wr.style.cssText = 'margin-top:6px;border:0;background:var(--acc);color:#fff;border-radius:8px;padding:6px 12px;font-size:13px'; wr.addEventListener('click', function () { openChat(R.norm(bs.call)); }); info.appendChild(wr);
    } else if (best >= 0) { var p = mapPts[best]; info.appendChild(el('b', '', 'Punto del ' + dayLabel(p.ts).toLowerCase() + ' ' + hhmm(p.ts) + ' \u00b7 ' + kindName(p.kind))); info.appendChild(el('small', '', (p.gps ? 'posizione GPS' : 'solo locatore') + ' \u00b7 ' + p.lat.toFixed(5) + ', ' + p.lon.toFixed(5))); }
    else if (mio) { info.appendChild(el('b', '', miaSigla() + ' \u00b7 la tua scheda')); info.appendChild(el('small', '', 'mappa centrata su di te \u00b7 posizione GPS di adesso')); }
    else { renderMap(); return; }
    if (mapFollow && bs) info.appendChild(el('small', '', 'Mappa centrata su ' + bs.call + ' (+ e \u2212 per lo zoom, Tutto per tornare)'));
    drawMap(now, mapPts[mapPts.length - 1] || null);
  });
  // BT esiste solo piu' avanti nel file: all'avvio con «Internet» gia' scelto la lettura del reflector NON si puo' chiamare (era l'errore della v48-v51: l'app restava bianca)
  function setMapMode(m) { mapMode = m; if (m === 'osm' && BT) reflRefresh(false); try { localStorage.setItem('mapMode', m); } catch (e) { /* ok */ } Array.prototype.forEach.call(document.querySelectorAll('#m-mode button'), function (b) { b.classList.toggle('on', b.dataset.m === m); }); if ($('s-map').classList.contains('on')) renderMap(); }       // anche l'intestazione cambia con la mappa (prova dell'autore: il testo in alto restava quello di prima)
  Array.prototype.forEach.call(document.querySelectorAll('#m-mode button'), function (b) { b.addEventListener('click', function () { setMapMode(b.dataset.m); }); });
  setMapMode(mapMode);
  $('m-clear').addEventListener('click', function () { confirmBox('Cancellare la traccia?', 'Si cancellano i punti trasmessi salvati sul telefono.', 'Cancella', async function () { await BT.puntiTxSvuota(); mapSel = -1; await renderMap(); }); });
  function zoomBy(d) {
    if (!mapFollow && !mapFree && mapAuto) { mapFree = { lat: mapAuto.lat, lon: mapAuto.lon }; mapZoom = null; mapAdj = 0; redrawMap(); }      // entra nella vista libera con lo zoom di adesso
    mapAdj = Math.max(-6, Math.min(6, mapAdj + d)); redrawMap();
       // d in quarti di livello (25/12/2026: 4 scalini per livello, richiesta dell'autore)
  }
  function redrawMap() { if (mapLast) drawMap(mapLast[0], mapLast[1]); }
  if (window.ResizeObserver) { var roT = 0; new ResizeObserver(function () { clearTimeout(roT); roT = setTimeout(function () { if ($('s-map').classList.contains('on')) redrawMap(); }, 60); }).observe($('m-cv')); }       // la mappa si ridisegna se cambia la misura (testo piu' lungo sotto, rotazione)
  function mapOnStato() { if ($('s-map').classList.contains('on')) renderMap(); }

  // ----- scrivere
  function updateSend() { var has = $('txt').value.trim().length > 0; $('send').hidden = !has; $('mic').hidden = has; }
  $('txt').addEventListener('input', updateSend);
  // ----- invio diretto / via nodo (25/12/2026): il nodo si sceglie a mano, per chat; vale anche per i CQ. La spunta MeshCom e' nel menu (sezione MeshCom).
  function meshcomOn() { try { return localStorage.getItem('vl_meshcom') === '1'; } catch (e) { return false; } }
  function viaMem(key) { try { return localStorage.getItem('vl_via:' + key) || ''; } catch (e) { return ''; } }
  function viaMemSet(key, v) { try { if (v) localStorage.setItem('vl_via:' + key, v); else localStorage.removeItem('vl_via:' + key); } catch (e) { /* senza memoria */ } }
  function viaOn() { return $('v-nodo').classList.contains('on'); }
  function viaScelto() { if (!viaOn()) return ''; var v = $('v-call').value.trim().toUpperCase(); return /^[A-Z0-9\/-]{1,8}$/.test(v) ? v : null; }
  function viaMostra(on) { $('v-dir').classList.toggle('on', !on); $('v-nodo').classList.toggle('on', on); $('v-call').hidden = !on; }
  async function viaSuggerimenti() {
    var l = $('v-list'); l.textContent = '';
    var visti = {};
    try { var dn = parseNodi(await BT.nodi()); if (dn) dn.nodi.forEach(function (n) { visti[n.call] = 1; }); } catch (e0) { /* senza lista dei nodi */ }
    try { parseViste(await BT.viste()).filter(function (p) { return /\//.test(p.call || ''); }).slice(0, 8).forEach(function (p) { visti[p.call] = 1; }); } catch (e) { /* senza stazioni sentite */ }
    Object.keys(visti).forEach(function (c) { var o = document.createElement('option'); o.value = c; l.appendChild(o); });
  }
  function viaCarica(key) { var v = viaMem(key); $('v-call').value = v; viaMostra(!!v); viaSuggerimenti(); }
  $('v-dir').addEventListener('click', function () { viaMostra(false); if (cur) viaMemSet(cur, ''); });
  $('v-nodo').addEventListener('click', function () { viaMostra(true); $('v-call').focus(); viaSuggerimenti(); });
  $('v-call').addEventListener('input', function () { var v = $('v-call').value.trim().toUpperCase(); if (cur && /^[A-Z0-9\/-]{1,8}$/.test(v)) viaMemSet(cur, v); });
  async function sendText() {
    var t = $('txt').value.trim(); if (!t || !cur) return; $('txt').value = ''; updateSend(); await S.setDraft(cur, '');
    // il messaggio nasce «in coda»; parte da solo appena la scheda e' pronta (nextSend)
    if (new TextEncoder().encode(t).length > 1024) { toast('Testo troppo lungo: al massimo 1 kB'); $('txt').value = t; updateSend(); return; }
    var mc = meshcomOn(), via = viaScelto();
    if (via === null) { toast('Via nodo: scrivi il nominativo del nodo'); $('txt').value = t; updateSend(); return; }
    if (mc && !/^[\x20-\x7E]{1,150}$/.test(t)) { toast('Compatibile MeshCom: solo lettere ASCII senza accenti, al massimo 150 caratteri'); $('txt').value = t; updateSend(); return; }
    await S.addMessage({ dir: 'out', kind: 'text', to: cur === 'CQ' ? 'CQ' : cur, text: t, state: 'queued', meta: (mc || via) ? { meshcom: mc || undefined, via: via || undefined } : undefined });
    await renderChat();
    nextSend();
  }

  // ----- immagini (3d): scelta, tre preset con il tempo stimato, JPEG progressivo a tre livelli (jpeg_prog.js, come la pagina del telefono)
  var PRESET = [{ nome: 'Piccola', byte: 5000 }, { nome: 'Media', byte: 10000 }, { nome: 'Grande', byte: 40000 }, { nome: 'Massima', byte: 64000 }];      // 64 kB = il massimo dell'oggetto, come la vecchia pagina
  var RATE_BPS_IMG = 3200;                     // velocita' netta ideale di R7 (docs/scala-modi.md): i secondi sono una STIMA; il vero tempo lo dice la scheda a invio iniziato
  function stimaS(byte) { return Math.max(1, Math.floor(byte * 8 / RATE_BPS_IMG)); }
  function stimaTxt(sec) { return sec <= 120 ? sec + ' s' : String(Math.round(sec / 60 * 10) / 10).replace('.', ',') + ' min'; }
  function dilog(t) { try { if (window.VLBle && window.VLBle.scrivi) window.VLBle.scrivi(t); } catch (e) { /* senza diario */ } }
  function pausa() { return new Promise(function (r) { setTimeout(r, 0); }); }
  var imgSrc = null;          // l'immagine scelta, gia' decodificata e ridotta UNA volta (23/12/2026: al primo tentativo la preparazione si e' bloccata; prima ogni preset rileggeva e ridisegnava la foto intera)
  async function preparaSorgente(file) {
    if (imgSrc && imgSrc.file === file) return imgSrc;
    var t0 = Date.now();
    dilog('immagine scelta: ' + (file.name || '?') + ', ' + file.size + ' byte, ' + (file.type || '?'));
    var bmp = await createImageBitmap(file);
    var sc = Math.min(1, 640 / Math.max(bmp.width, bmp.height)), w = Math.max(1, Math.round(bmp.width * sc)), h = Math.max(1, Math.round(bmp.height * sc));
    var cv = document.createElement('canvas'); cv.width = w; cv.height = h; cv.getContext('2d').drawImage(bmp, 0, 0, w, h);
    dilog('immagine decodificata ' + bmp.width + 'x' + bmp.height + ' e ridotta a ' + w + 'x' + h + ' in ' + (Date.now() - t0) + ' ms');
    try { bmp.close(); } catch (e) { /* vecchio WebView */ }
    imgSrc = { file: file, cv: cv, w: w, h: h };
    return imgSrc;
  }
  async function comprimiImg(file, target) {
    var t0 = Date.now(), src = await preparaSorgente(file), bmp = { width: src.w, height: src.h }, cv = document.createElement('canvas'), cx = cv.getContext('2d'), lati = [320, 256, 192, 160, 128, 96, 64, 48, 32], qs = [0.85, 0.75, 0.65, 0.55, 0.45, 0.35, 0.25, 0.15];
    for (var a = 0; a < lati.length; a++) {
      var sc = Math.min(1, lati[a] / Math.max(bmp.width, bmp.height)), w = Math.max(1, Math.round(bmp.width * sc)), h = Math.max(1, Math.round(bmp.height * sc));
      cv.width = w; cv.height = h; cx.drawImage(src.cv, 0, 0, w, h);
      for (var b = 0; b < qs.length; b++) {
        await pausa();                                                                         // la pagina resta viva fra un tentativo e l'altro
        var blob = await new Promise(function (r) { cv.toBlob(r, 'image/jpeg', qs[b]); });
        if (!blob) continue;
        var base = new Uint8Array(await blob.arrayBuffer()), prog;
        try { prog = window.JpegProg.transcode(base); } catch (e) { prog = { data: base, ends: [base.length] }; }       // se non riesce resta un livello solo
        if (prog.data.length <= target) { dilog('immagine compressa: ' + w + 'x' + h + ', ' + prog.data.length + ' byte, ' + prog.ends.length + ' livelli, in ' + (Date.now() - t0) + ' ms'); return { data: prog.data, ends: prog.ends, w: w, h: h }; }
      }
    }
    return null;
  }
  $('att').addEventListener('click', function () { if (!cur) return; $('imgin').value = ''; $('imgin').click(); });
  $('imgin').addEventListener('change', async function () {
    var f = $('imgin').files[0]; $('imgin').value = ''; if (!f || !cur) return;
    var dest = cur, scelto = 1, ris = null, body = el('div'), img = el('img', 'pre'), lista = el('div'), info = el('div', 'muted'), av = el('div', 'warn2'), occupato = false;
    body.appendChild(img);
    PRESET.forEach(function (p, i) {
      var row = el('div', 'preset' + (i === scelto ? ' on' : '')), l = el('span', '', p.nome), r = el('small', '', 'fino a ' + kb(p.byte) + ' \u00b7 circa ' + stimaTxt(stimaS(p.byte)) + ' a R7');
      row.appendChild(l); row.appendChild(r); row.dataset.i = i;
      row.addEventListener('click', function () { scelto = i; Array.prototype.forEach.call(lista.children, function (c, k) { c.classList.toggle('on', k === i); }); fai(); });
      lista.appendChild(row);
    });
    body.appendChild(lista); body.appendChild(info); body.appendChild(av);
    var url = null, giro = 0;
    async function fai() {
      occupato = true; info.className = 'muted'; info.textContent = 'Comprimo...'; av.textContent = ''; ris = null;
      var gettone = ++giro, scaduto = false;
      var guardia = setTimeout(function () { scaduto = true; info.className = 'warn2'; info.textContent = 'Sto ancora preparando l\'immagine... se non finisce tocca un\'altra dimensione per riprovare.'; dilog('preparazione dell\'immagine lenta: oltre 15 s'); }, 15000);
      try { ris = await comprimiImg(f, PRESET[scelto].byte); } catch (e) { ris = null; dilog('preparazione dell\'immagine FALLITA: ' + String(e && e.message || e)); }
      clearTimeout(guardia);
      if (gettone !== giro) return;                          // e' partita un'altra preparazione (altra dimensione): questa e' vecchia
      occupato = false;
      if (!ris) { info.className = 'err'; info.textContent = 'Immagine non leggibile o troppo grande per questa dimensione: scegli un limite piu\' alto.'; return; }
      if (url) URL.revokeObjectURL(url); url = URL.createObjectURL(new Blob([ris.data], { type: 'image/jpeg' })); img.src = url;
      var sec = stimaS(ris.data.length), pct = ris.ends.map(function (e) { return Math.round(100 * e / ris.data.length) + '%'; }).join(', ');
      info.className = 'muted'; info.textContent = ris.w + '\u00d7' + ris.h + ' pixel, ' + kb(ris.data.length) + ', ' + ris.ends.length + ' ' + (ris.ends.length > 1 ? 'livelli (' + pct + ' cumulati)' : 'livello') + ' \u00b7 a R7 circa ' + stimaTxt(sec) + ' (stima).';
      if (sec > 120) av.textContent = 'Occhio: a R7 servono piu\' di 2 minuti. Con un gradino piu\' lento anche molto di piu\'.';
    }
    modal('Invia un\'immagine a ' + (dest === 'CQ' ? 'tutti (CQ)' : dest), body, [
      { label: 'Annulla', fn: function () { if (url) URL.revokeObjectURL(url); } },
      { label: 'Invia', cls: 'p', fn: async function () {
        if (!ris || occupato) { toast('Aspetta la compressione'); return; }
        var nome = (f.name || 'immagine').replace(/\.[^.]*$/, '') + '.jpg';
        await S.addMessage({ dir: 'out', kind: 'image', to: dest, state: 'queued', name: nome, meta: { w: ris.w, h: ris.h, ends: ris.ends } }, ris.data);
        if (url) URL.revokeObjectURL(url);
        if (cur === dest) await renderChat(); nextSend();
      } }
    ]);
    await fai();
  });

  // ----- invio dalla coda (3c1): un testo alla volta, il piu' vecchio «in coda», quando la scheda e' pronta
  var NETBPS = [16131, 14984, 12349, 23555, 15427, 8447, 5003, 2866, 1457, 802, 158, 59, 29, 15, 7];      // velocita' nette del modello del protocollo (tools/protocollo_immagini.py, SX1278): bit/s per gradino R0-R14
  var ERRORI = { 101: 'la scheda si e\' riavviata prima della conferma', 102: 'la scheda non e\' passata ai Dati entro 90 s', 103: 'passaggio ai Dati non accettato', 100: 'nessuna conferma dopo 5 tentativi', 10: 'la scheda e\' in modo Voce: passala ai Dati', 1: 'la scheda e\' occupata', 2: 'oggetto troppo grande', 3: 'memoria della scheda', 4: 'manca la posizione della scheda (GPS o locatore)', 5: 'comando non valido', 6: 'CRC', 7: 'tipo non valido', 8: 'sessione scaduta', 9: 'la scheda non ha il nominativo', 12: 'il destinatario ha rifiutato', 13: 'il destinatario non ha risposto in tempo' };
  var DIAG = { 1: 'nessuna risposta al primo contatto', 2: 'negoziazione del gradino fallita', 3: 'offerta non accettata', 4: 'tempo massimo scaduto', 5: 'nessun progresso', 6: 'collegamento perso', 7: 'conferma finale non arrivata', 8: 'CQ: nessun partecipante', 100: 'telefono sparito', 101: 'annullato', 102: 'il destinatario ha detto NO', 103: 'il destinatario non ha risposto' };
  var sendingId = null, sendBusy = false, lastSendErr = '';
  async function nextSend() {
    if (!window.VLBle || !window.VLBle.disponibile || sendingId !== null || sendBusy || !S) return;
    if (window.VLBle.ultimo().stato !== 'pronto') return;
    sendBusy = true;
    try {
      var oldest = null, chats = await S.listChats();
      for (var i = 0; i < chats.length; i++) {
        var ms = await S.listMessages(chats[i].id, { limit: 500 });
        ms.forEach(function (m) { if (m.dir === 'out' && (m.kind === 'text' || m.kind === 'image') && m.state === 'queued' && (!oldest || m.ts < oldest.ts)) oldest = m; });
      }
      if (!oldest) return;
      sendingId = oldest.id; await S.updateMessage(oldest.id, { state: 'sending' }); await refreshOpen();
      radioDi(oldest.id).dest = oldest.to;
      try {
        if (oldest.kind === 'image' && window.VLBle.ultimo().modo !== 'dati') { avviaPassaggio(oldest); return; }      // la scheda e' in Voce: per le immagini deve passare ai Dati (si riavvia)
        if (oldest.kind === 'image') { var ab = await S.getData(oldest.id); radioDi(oldest.id).size = ab.byteLength; await window.VLBle.inviaOggetto(oldest.id, oldest.to, 2, ab, oldest.meta || {}); }
        else if (new TextEncoder().encode(oldest.text).length <= ((oldest.meta || {}).meshcom ? 150 : 140)) await window.VLBle.inviaMsg(oldest.id, oldest.to, oldest.text, !!(oldest.meta || {}).meshcom, (oldest.meta || {}).via || '');      // messaggio corto: pacchetto autonomo con ACK
        else await window.VLBle.invia(oldest.id, oldest.to, oldest.text);
      }
      catch (e) { sendingId = null; lastSendErr = String(e && e.message || e); $('via').lastChild.textContent = 'invio non partito: ' + lastSendErr; await S.updateMessage(oldest.id, { state: 'queued' }); await refreshOpen(); }
    } catch (e0) { $('via').lastChild.textContent = 'invio: errore ' + (e0 && e0.message || e0); }
    finally { sendBusy = false; }
  }
  // ----- passaggio ai Dati per le immagini (23/12/2026, decisioni dell'autore): la scheda in Voce standard non puo' mandare immagini (RAM); l'app la porta in Dati con «MODO DATI» (la scheda
  // si riavvia, circa 15 s), aspetta il ricollegamento e il modo Dati, poi manda l'immagine. Si ritorna in Voce SOLO a comando (barra in alto, o la domanda a invio finito).
  var passaggio = null, passatoIo = false;                      // passaggio: { id, t0 } mentre si aspetta il modo Dati; passatoIo: e' stata l'app a portare la scheda in Dati
  function datiOk() { try { return localStorage.getItem('vl_dati_ok') === '1'; } catch (e) { return false; } }
  // PROVA A BANCO (27/12/2026): «solo via nodo» sulla scheda ricevente: ignora la copia DIRETTA dei messaggi via nodo. Lo stato sta nell'app (la scheda lo perde allo spegnimento): a ogni collegamento l'app lo rimanda.
  function soloNodoOn() { try { return localStorage.getItem('vl_solo_nodo') === '1'; } catch (e) { return false; } }
  function soloNodoSet(v) { try { localStorage.setItem('vl_solo_nodo', v ? '1' : '0'); } catch (e) { /* senza memoria */ } }
  function soloNodoBanner() { var b = document.querySelector('.banner'); if (b) b.textContent = soloNodoOn() ? 'PROVA: ignoro i messaggi via nodo arrivati in diretto' : 'IN SVILUPPO: vocale e inoltro non ancora provati'; }
  function datiOkSet(v) { try { localStorage.setItem('vl_dati_ok', v ? '1' : '0'); } catch (e) { /* senza memoria */ } }
  function chiedi(titolo, testo, bottoni) {
    return new Promise(function (ok) {
      modal(titolo, el('div', '', testo), bottoni.map(function (b) { return { label: b.label, cls: b.cls, fn: function () { ok(b.v); } }; }));
    });
  }
  async function fallisciInvio(id, codice, perche) {
    var m = await S.getMessage(id); passaggio = null;
    if (m) { var meta = Object.assign({}, m.meta || {}); meta.err = (codice && ERRORI[codice]) || perche || 'invio non riuscito'; await S.updateMessage(id, { state: 'failed', meta: meta }); }
    if (sendingId === id) sendingId = null;
    delete radio[id]; await refreshOpen(); nextSend();
  }
  async function avviaPassaggio(m) {
    var u = window.VLBle.ultimo();
    if (!datiOk()) {
      var r = await chiedi('Passo ai Dati?', 'Per mandare le immagini la scheda deve passare dal modo Voce al modo Dati: si riavvia (circa 15 secondi) e la voce resta spenta finche\' non la riporti in Voce standard. I messaggi di testo funzionano in tutti e due i modi. Ricordo la scelta: la cambi dal menu.', [{ label: 'No', v: 'no' }, { label: 'Passo ai Dati', cls: 'p', v: 'si' }]);
      if (r !== 'si') { await fallisciInvio(m.id, 103); return; }
      datiOkSet(true);
    }
    var n = u.pendenti || 0;
    if (n > 0) {
      var r2 = await chiedi('Messaggi in attesa', 'Ci sono ' + n + (n === 1 ? ' messaggio' : ' messaggi') + ' senza conferma. Il riavvio della scheda li fa perdere di vista (restano «inviato»). Aspetto la conferma (fino a 60 s) o passo lo stesso?', [{ label: 'Annulla', v: 'no' }, { label: 'Passo lo stesso', v: 'vai' }, { label: 'Aspetto', cls: 'p', v: 'att' }]);
      if (r2 === 'no') { await fallisciInvio(m.id, 103); return; }
      if (r2 === 'att') {
        radioRiga(m.id, 'Aspetto la conferma dei messaggi in attesa'); refreshOpen();
        var t0 = Date.now(); while ((window.VLBle.ultimo().pendenti || 0) > 0 && Date.now() - t0 < 60000) await new Promise(function (r3) { setTimeout(r3, 500); });
      }
    }
    var rr = radioDi(m.id); rr.t0 = Date.now(); radioRiga(m.id, 'Passo ai Dati: la scheda si riavvia (circa 15 s)'); radioOra(m.id, 'La scheda passa al modo Dati e si riavvia: aspetto il ricollegamento');
    passaggio = { id: m.id, t0: Date.now() }; passatoIo = true; refreshOpen();
    try { await window.VLBle.comando('MODO DATI'); } catch (e) { await fallisciInvio(m.id, 0, 'comando alla scheda non partito: ' + String(e && e.message || e)); }
  }
  async function continuaPassaggio() {
    if (!passaggio) return;
    var u = window.VLBle.ultimo(), id = passaggio.id;
    var scaduto = Date.now() - passaggio.t0 > 90000;      // dopo 90 s senza «modo Dati» si prova comunque (un firmware senza voce non lo dice mai): se la scheda e' davvero in Voce risponde errore 10
    if (!scaduto && (u.stato !== 'pronto' || u.modo !== 'dati')) return;
    if (scaduto && u.stato !== 'pronto') { await fallisciInvio(id, 102); return; }
    passaggio = null;
    var m = await S.getMessage(id); if (!m) { sendingId = null; return; }
    radioRiga(id, 'La scheda e\' in modo Dati: mando l\'immagine'); radioOra(id, 'La scheda e\' in modo Dati: mando l\'immagine');
    try { var ab = await S.getData(id); radioDi(id).size = ab.byteLength; await window.VLBle.inviaOggetto(id, m.to, 2, ab, m.meta || {}); }
    catch (e) { await fallisciInvio(id, 0, 'invio non partito: ' + String(e && e.message || e)); }
  }
  // Dopo un'immagine/file consegnato a una persona, il ritorno in Voce aspetta la conferma del TELEFONO del destinatario (secondo ACK): tornare subito in Voce farebbe perdere il frame
  // (la scheda non ascolterebbe piu' a R10). Al massimo 15 s (25/12/2026): poi il pulsante si riattiva da solo.
  var attesaTel = null; function attesaTelMs() { return window.__attesaTelMs || 15000; }       // __attesaTelMs: solo per la prova di pagina
  function telInAttesa() { if (attesaTel && Date.now() - attesaTel.t0 >= attesaTelMs()) attesaTel = null; return !!attesaTel; }
  function aggiornaBarra() { var a = telInAttesa(); Array.prototype.forEach.call(document.querySelectorAll('.modobar button'), function (b) { b.disabled = a; b.textContent = a ? 'Aspetto la conferma del telefono\u2026' : 'Torna in Voce standard'; }); }
  setInterval(aggiornaBarra, 500);
  function tornaInVoce() {
    if (telInAttesa()) { toast('Aspetto la conferma del telefono del destinatario (al massimo 15 s)'); return; }
    window.VLBle.comando('MODO VSTD').then(function () { toast('La scheda torna in Voce standard: si riavvia'); passatoIo = false; }).catch(function (e) { toast('Comando non partito: ' + String(e && e.message || e)); });
  }
  Array.prototype.forEach.call(document.querySelectorAll('.modobar button'), function (b) { b.addEventListener('click', tornaInVoce); });
  async function refreshOpen() { if (cur) { await renderChat(); } else { await renderList(); } }
  // operazioni sui messaggi inviati in fila (la conferma del telefono non deve sorpassare la «consegnato alla scheda»)
  var codaOp = Promise.resolve();
  function coda(fn) { codaOp = codaOp.then(fn).catch(function () { /* una alla volta */ }); return codaOp; }
  // il telefono del destinatario ha il messaggio (secondo ACK): gli id arrivano dal servizio, anche se l'app era chiusa quando e' successo
  async function consumaTel() {
    var ids = []; try { ids = await window.VLBle.telFatti(); } catch (e) { return; }
    for (var i = 0; i < ids.length; i++) {
      var m = await S.getMessage(ids[i]); if (!m || m.state === 'phone') continue;
      var meta = Object.assign({}, m.meta || {}); if (meta.radio && meta.radio.righe) meta.radio.righe = meta.radio.righe.concat([{ t: Date.now(), txt: 'Il telefono del destinatario ha ricevuto il messaggio' }]).slice(-12);
      await S.updateMessage(m.id, { state: 'phone', meta: meta });
      if (attesaTel && attesaTel.id === m.id) { attesaTel = null; aggiornaBarra(); }
    }
    if (ids.length) await refreshOpen();
  }
  async function fineInvio(e) {
    var m = await S.getMessage(e.id); if (!m) { sendingId = null; return; }
    var meta = Object.assign({}, m.meta || {}), st;
    delete progress[e.id];
    if (e.esito === 0) st = m.to === 'CQ' ? 'sent' : (m.state === 'phone' ? 'phone' : 'delivered');
    else { st = 'failed'; meta.err = e.esito === 2 ? 'annullato' : (e.codice && ERRORI[e.codice]) || (e.motivo && DIAG[e.motivo]) || 'trasmissione radio fallita'; }
    var rd = radio[e.id]; delete radio[e.id];
    if (rd && e.esito === 0 && e.motivo && m.kind === 'text') { var hs = []; if (e.motivo & 1) hs.push('R5'); if (e.motivo & 2) hs.push('R10'); if (e.motivo & 4) hs.push('R11'); radioRiga2(rd, 'Il destinatario ha sentito la copia a: ' + hs.join(', ')); }
    if (rd) { radioRiga2(rd, e.esito === 0 ? (m.kind === 'text' ? 'La scheda del destinatario ha risposto (ACK): aspetto il telefono' : 'Consegnato alla scheda del destinatario') : e.esito === 2 ? 'Annullato' : 'Fallito' + (meta.err ? ': ' + meta.err : '')); meta.radio = { rung: rd.rung, eta: rd.eta, durataS: Math.round((Date.now() - rd.t0) / 1000), righe: rd.righe.slice(-16) }; }
    await S.updateMessage(e.id, { state: st, meta: meta });
    if (sendingId === e.id) sendingId = null;
    await refreshOpen(); nextSend();
    if ((m.kind === 'image' || m.kind === 'file') && e.esito === 0 && m.to !== 'CQ') { attesaTel = { id: m.id, t0: Date.now() }; aggiornaBarra(); }
    if (m.kind === 'image' && e.esito === 0 && passatoIo && window.VLBle.ultimo().modo === 'dati') {      // immagine inviata dopo che l'app ha portato la scheda in Dati: si propone il ritorno, che resta a comando
      passatoIo = false;
      (async function () {                                                   // senza bloccare la coda delle operazioni: la conferma del telefono passa da li'
        while (telInAttesa()) await new Promise(function (r3) { setTimeout(r3, 300); });                      // prima la conferma del telefono (o 15 s), poi la domanda
        aggiornaBarra();
        var rv = await chiedi('Immagine inviata', 'La scheda e\' ancora in modo Dati e la voce e\' spenta. Torno in Voce standard (la scheda si riavvia)?', [{ label: 'Resto in Dati', v: 'no' }, { label: 'Torna in Voce standard', cls: 'p', v: 'si' }]);
        if (rv === 'si') tornaInVoce();
      })();
    }
  }
  if (window.VLBle && window.VLBle.disponibile) {
    window.VLBle.onInvio(function (e) {
      if (e.id >= 900000000) return;                           // richiesta di servizio (lista dei nodi): non e' un messaggio della chat
      if (e.fase === 'copia') {                              // messaggio corto: una copia e' uscita a questo gradino
        var rc = radioDi(e.id); if (e.rung >= 0) rc.rung = e.rung;
        radioRiga(e.id, 'Tentativo ' + e.pct + ': copia trasmessa a R' + e.rung + ' (' + rungKind(e.rung) + ')'); radioOra(e.id, 'Copia a R' + e.rung + ' trasmessa (tentativo ' + e.pct + '): aspetto l\'ACK'); refreshOpen(); return;
      }
      if (e.fase === 'nodo' || e.fase === 'rete') {            // via nodo: il nodo ha preso in carico / dice che cosa ha saputo dal reflector
        coda(async function () { var mm = await S.getMessage(e.id); if (!mm) return; var meta = Object.assign({}, mm.meta || {}); meta.nodo = true; if (e.fase === 'rete') meta.rete = e.pct; await S.updateMessage(e.id, { meta: meta }); radioRiga2(radioDi(e.id), e.fase === 'rete' ? 'Il nodo dice' + reteTxt(e.pct).replace(' \u00b7', ':') : 'Il nodo ha preso in carico il messaggio'); await refreshOpen(); });
        return;
      }
      if (e.fase === 'fine') { if (e.rung >= 0 && e.esito === 0) radioDi(e.id).rung = e.rung; coda(function () { return fineInvio(e); }); return; }
      if (e.fase === 'telefono') { coda(consumaTel); return; }
      if (e.fase === 'trasmesso') {                         // messaggio corto trasmesso: «inviato»; la conferma (ACK) arriva dopo e la coda puo' proseguire
        radioRiga(e.id, 'Trasmesso: aspetto la conferma (ACK) del destinatario'); radioOra(e.id, 'Trasmesso: aspetto l\'ACK; se non arriva la scheda ritenta dopo 10 s, 30 s, 2 min e 10 min');
        S.updateMessage(e.id, { state: 'sent' }).then(function () { if (sendingId === e.id) sendingId = null; refreshOpen(); nextSend(); }); return;
      }
      if (e.fase === 'inizio') { radio[e.id] = { rung: -1, eta: 0, t0: Date.now(), righe: [], size: (radio[e.id] || {}).size }; radioRiga(e.id, 'Invio avviato: chiedo alla scheda'); radioOra(e.id, 'Chiedo alla scheda di partire'); refreshOpen(); }
      if (e.fase === 'chiedo') { var cq = false; radioRiga(e.id, 'Avviso a R5: chiedo di aprire i dati e aspetto il SI'); radioOra(e.id, 'Avviso a R5: chiedo al destinatario (o al nodo) di aprire i dati. Aspetto il SI per al massimo 10 s (20 s per un CQ); se e\' gia\' in Dati non risponde e si parte comunque.'); refreshOpen(); }
      if (e.fase === 'si') { radioRiga(e.id, 'Avviso concluso: passo ai dati'); radioOra(e.id, 'Avviso concluso: riapro la radio sui dati e rimando la richiesta'); refreshOpen(); }
      if (e.fase === 'invio') { progress[e.id] = { pct: 0, eta: e.eta || 0 }; var rr = radioDi(e.id); rr.eta = e.eta || 0; if (e.rung >= 0) rr.rung = e.rung; radioRiga(e.id, 'La scheda e\' pronta: gradino R' + e.rung + ' ' + rungKind(e.rung) + ' (' + rungDet(e.rung) + '), tempo stimato ' + (e.eta || '?') + ' s'); refreshOpen(); }
      if (e.fase === 'avanza') { progress[e.id] = { pct: e.pct, eta: (progress[e.id] || {}).eta || 0 }; refreshOpen(); }
    });
    window.VLBle.onFase(function (e) {
      var t = faseTxt(e); if (!t) return;
      var r = radioDi(e.id), vecchio = r.rung; if (e.phase === 5) r.rung = e.cur; else if ((e.phase === 3 || e.phase === 4) && e.target >= 0) r.rung = e.target;
      if (r.rung !== vecchio && r.rung >= 0 && r.size) { r.eta = Math.max(1, Math.round(r.size * 8 / NETBPS[r.rung])); }          // il tempo dei dati si rifa' per il gradino in uso (prima restava quello di R10: «lento, 9 min» anche a R1)
      radioRiga(e.id, t); radioOra(e.id, faseOra(e, r)); refreshOpen();
    });
    window.VLBle.onStato(function () { nextSend(); continuaPassaggio(); coda(consumaTel); });
    coda(consumaTel);
    window.VLBle.onRiproduzione(function () { fineSuono(); });
    setInterval(function () { nextSend(); continuaPassaggio(); }, 5000);
  }
  $('send').addEventListener('click', sendText);
  $('txt').addEventListener('keydown', function (e) { if (e.key === 'Enter') sendText(); });

  // ----- registrazione (solo l'aspetto: il codec arriva con il passo 4, nessun messaggio si salva)
  var rec = null;
  function recUpdate() {
    var s = (Date.now() - rec.t0) / 1000; if (s >= MAX_S) { recStop(); return; }
    $('rec-t').textContent = mmss(s); wave($('rec-wv'), 34, Math.min(34, Math.round(s)), Math.round(s * 11) + 5);
    var bytes = Math.round(s * VOICE_BPS); $('rec-est').textContent = 'Codec2 1200: circa ' + kb(bytes) + ' \u00b7 a R7 si trasmette in circa ' + Math.max(1, Math.round(bytes * 8 / RATE_BPS)) + ' s (ideale)';
  }
  // Registrazione nativa (passo 4a): tieni premuto, rilascia per salvare, scorri a sinistra per annullare. Senza l'app per Android (anteprima nel browser) resta solo l'aspetto.
  var NATIVO = function () { return !!(window.VLBle && window.VLBle.disponibile); };
  async function recStart(e) {
    if (rec || !cur) return; e.preventDefault();
    var pid = e.pointerId, x0 = e.clientX;
    rec = { t0: Date.now(), x0: x0, annulla: false };
    try { $('mic').setPointerCapture(pid); } catch (x) { /* anteprima */ }
    if (NATIVO()) {
      try { await window.VLBle.registra(); }
      catch (er) {
        rec = null;
        var msg = String(er && er.message || er);
        if (/permesso/.test(msg)) { try { var p = await window.VLBle.microfono(); toast(p.microfono ? 'Microfono consentito: tieni premuto di nuovo' : 'Senza il microfono non si registra'); } catch (e2) { toast('Permesso del microfono non dato'); } }
        else toast('Registrazione non partita: ' + msg);
        return;
      }
    }
    $('mic').classList.add('on'); $('rec').hidden = false; $('txt').style.visibility = 'hidden'; recUpdate(); rec.iv = setInterval(recUpdate, 200);
  }
  function recMove(e) { if (!rec) return; var annulla = e.clientX - rec.x0 < -80; if (annulla !== rec.annulla) { rec.annulla = annulla; $('rec').classList.toggle('annulla', annulla); } }
  async function recStop(e) {
    if (!rec) return; clearInterval(rec.iv);
    var annulla = rec.annulla || (e && e.type === 'pointercancel'), s = (Date.now() - rec.t0) / 1000; rec = null;
    $('mic').classList.remove('on'); $('rec').hidden = true; $('rec').classList.remove('annulla'); $('txt').style.visibility = '';
    if (!NATIVO()) { if (s >= 0.5) toast('Il vocale si registra solo nell\'app per Android'); return; }
    var r;
    try { r = await window.VLBle.fermaRegistra(annulla || s < 0.5); } catch (er) { toast('Registrazione non riuscita: ' + (er && er.message || er)); return; }
    if (annulla) { toast('Vocale annullato'); return; }
    if (r.vuoto) { if (s >= 0.5) toast('Niente da salvare'); return; }
    await S.addMessage({ dir: 'out', kind: 'voice', to: cur === 'CQ' ? 'CQ' : cur, dur: Math.round(r.ms / 1000), state: 'queued', meta: { frames: r.frames } }, r.dati);
    await renderChat();
  }
  $('mic').addEventListener('pointerdown', recStart); $('mic').addEventListener('pointermove', recMove); $('mic').addEventListener('pointerup', recStop); $('mic').addEventListener('pointercancel', recStop);
  window.addEventListener('contextmenu', function (e) { if (e.target.closest && e.target.closest('#mic')) e.preventDefault(); });

  // ----- salvare un file ricevuto / esportare: su Android servira' una piccola parte nativa (punto aperto); intanto lo scarico del browser
  function download(name, mime, ab) {
    if (window.VLNative && window.VLNative.saveFile) { window.VLNative.saveFile(name, mime, ab); return; }
    var a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([ab], { type: mime })); a.download = name; document.body.appendChild(a); a.click(); setTimeout(function () { URL.revokeObjectURL(a.href); a.remove(); }, 1500);
  }
  async function saveFile(m) { var ab = await S.getData(m.id); if (!ab) { toast('Contenuto non disponibile'); return; } download(m.name || ('file-' + m.id), m.mime || 'application/octet-stream', ab); }

  // ----- menu dell'elenco
  function item(t, sub, fn, cls) { var d = el('div', 'mi ' + (cls || ''), t); if (sub) d.appendChild(el('small', '', sub)); d.addEventListener('click', function () { closeModal(); fn(); }); return d; }
  $('menu').addEventListener('click', async function () {
    var u = await S.usage(), body = el('div');
    body.appendChild(el('div', 'muted', 'Memoria: ' + u.messages + ' messaggi, ' + kb(u.bytes) + '. Tutto resta sul telefono finche\' non lo cancelli.'));
    body.appendChild(item('Esporta le chat', 'salva un file con tutti i messaggi', exportAll));
    body.appendChild(item('Importa un\'esportazione', 'aggiunge i messaggi di un file salvato prima', function () { $('imp').click(); }));
    body.appendChild(item('La mia posizione', 'locatore e coordinate da dire a voce o copiare (senza rete)', miaPosizioneDlg));
    body.appendChild(item('Posizione', 'GPS del telefono e locatore di riserva', posizioneDlg));
    if (window.VLBle && window.VLBle.disponibile) body.appendChild(item(datiOk() ? 'Immagini: chiedi prima di passare ai Dati' : 'Immagini: passa ai Dati senza chiedere', datiOk() ? 'adesso passa da solo; tocca per tornare a chiedere' : 'adesso chiede conferma; tocca per passare da solo', function () { datiOkSet(!datiOk()); toast(datiOk() ? 'Le immagini portano la scheda in Dati senza chiedere' : 'Prima di passare ai Dati chiedero\' conferma'); }));
    if (window.VLBle && window.VLBle.disponibile) body.appendChild(item(soloNodoOn() ? 'Prova: solo via nodo (ACCESO)' : 'Prova: solo via nodo (spento)', soloNodoOn() ? 'la scheda ignora i messaggi via nodo arrivati in diretto; tocca per spegnere' : 'per le prove a banco: la scheda ricevente ignora la copia diretta dei messaggi via nodo e accetta solo quella ripetuta dal nodo', function () {
      soloNodoSet(!soloNodoOn()); soloNodoBanner();
      var s = BT.ultimo();
      if (s.stato === 'pronto') { soloNodoInviato = soloNodoOn(); BT.comando(soloNodoOn() ? 'SOLONODO ON' : 'SOLONODO OFF').catch(function (e) { toast('Comando non partito: ' + String(e && e.message || e)); }); toast(soloNodoOn() ? 'Solo via nodo: la scheda ignora i messaggi via nodo arrivati in diretto' : 'Solo via nodo spento: la scheda accetta anche i diretti'); }
      else toast(soloNodoOn() ? 'Solo via nodo: si applica al collegamento con la scheda' : 'Solo via nodo spento');
    }));
    body.appendChild(item('Reflector (mappa Internet)', 'indirizzo della mappa pubblica del reflector', reflDlg));
    body.appendChild(item('MeshCom', meshcomOn() ? 'messaggi compatibili: acceso (ASCII, 150); qui in futuro l\'escursione' : 'messaggi compatibili: spento; qui in futuro l\'escursione', meshcomDlg));
    if (window.VLBle && window.VLBle.disponibile) body.appendChild(item('Nodi vicini', 'chiedi al nodo la lista dei nodi (nominativo, frequenza, posizione)', nodiDlg));
    body.appendChild(item('Diario', 'che cosa ha fatto l\'app: scheda, invii, posizione, aggiornamenti', diarioDlg));
    body.appendChild(item('Scheda Bluetooth', 'scegli la scheda, stato e diario del collegamento', schedaBt));
    if (window.VLBle && window.VLBle.disponibile) body.appendChild(item('Aggiorna l\'app', 'scarica l\'ultima versione e la installa sopra questa', aggiornaApp));
    if (window.VLBle && window.VLBle.disponibile) body.appendChild(item('Esci dall\'app', 'ferma il collegamento e chiude l\'app del tutto', function () { window.VLBle.esci().catch(function () { /* l'app si sta chiudendo */ }); }));
    body.appendChild(item('Cancella tutto', 'tutti i messaggi, dal telefono', function () { confirmBox('Cancellare tutto?', 'Si cancellano tutte le chat e i messaggi dal telefono. Non si puo\' annullare: se vuoi tenerli, prima esportali.', 'Cancella tutto', async function () { await S.deleteAll(); await renderList(); }); }, 'bad'));
    modal('Menu', body, [{ label: 'Chiudi' }]);
  });
  // ----- scheda Bluetooth (passo 3a): il collegamento lo tiene il servizio nativo; qui solo scelta, stato e diario
  var BT = window.VLBle;
  var STATI = { spento: 'non collegata', collego: 'collego...', servizi: 'collego...', saluto: 'collegata, saluto...', pronto: 'collegata', perso: 'collegamento perso' };
  var soloNodoInviato = false;
  function aggiornaConn() {
    var s = BT.ultimo(), t = $('conn-t'); t.textContent = '';
    soloNodoBanner();
    if (s.stato === 'pronto') { if (!soloNodoInviato && soloNodoOn()) { soloNodoInviato = true; BT.comando('SOLONODO ON').catch(function () { soloNodoInviato = false; }); } } else soloNodoInviato = false; var i = el('i', '', '\u25cf');
    i.style.color = s.stato === 'pronto' ? 'var(--ok, #1b9a46)' : s.stato === 'perso' ? 'var(--warn, #d98a0f)' : '';
    Array.prototype.forEach.call(document.querySelectorAll('.modobar'), function (b) { b.hidden = !(s.stato === 'pronto' && s.modo === 'dati'); });          // barra «scheda in Dati» (elenco e chat)
    var noPerm = s.stato === 'perso' && /permesso Bluetooth/.test(s.dettaglio || '');
    t.onclick = noPerm ? async function () { try { await BT.permessi(); await BT.rileggi(); } catch (e) { /* rifiutato */ } } : null; t.style.cursor = noPerm ? 'pointer' : '';
    if (noPerm) { t.appendChild(i); t.appendChild(document.createTextNode(' permesso Bluetooth mancante: tocca qui per concederlo')); return; }
    t.appendChild(i); t.appendChild(document.createTextNode(' scheda ' + (STATI[s.stato] || s.stato) + (s.stato !== 'spento' && (s.schedaCall || s.nome || s.addr) ? ' \u00b7 ' + (s.schedaCall || s.nome || s.addr) : '')));
  }
  BT.onStato(aggiornaConn);
  // ricezione in corso (24/12/2026): scheda con le fasi sopra l'elenco e dentro la chat del mittente. Fasi dalla scheda (E_RXSTATE): 1 avviso, 2 riavvio in Dati, 3 pronta e in attesa, 4 ricevo
  function aggiornaRx() {
    var s = BT.ultimo(), f = s.rxFase | 0, eta = s.rxT ? Date.now() - s.rxT : 0;
    var vis = f > 0 && ((f === 2 && eta < 45000) || (s.stato === 'pronto' && f !== 2 && eta < 60000));
    Array.prototype.forEach.call(document.querySelectorAll('.rxcard'), function (c) {
      var inChat = !!c.nextElementSibling && c.nextElementSibling.id === 'msgs';
      var mio = vis && (!inChat || (cur && R.norm(s.rxDa) === cur));
      c.hidden = !mio; if (!mio) { c.textContent = ''; c.dataset.f = ''; return; }
      var da = s.rxDa || 'un radioamatore', cosa = (s.rxCosa || '').replace(/^IMG\s*/, 'immagine ').replace(/(\d+)KB/, '$1 kB').trim();
      var key = f + '|' + da + '|' + (f === 4 ? Math.floor((s.rxValore | 0) / 5) : f === 1 ? s.rxValore : 0);
      if (c.dataset.f === key) return; c.dataset.f = key; c.textContent = '';
      var t = el('b', '', f === 1 ? da + ' vuole mandarti ' + (cosa || 'un file') : f === 4 ? 'Sto ricevendo da ' + da : da + ' ti sta mandando un\'immagine');
      c.appendChild(t);
      c.appendChild(el('small', '', f === 1 ? 'La scheda accetta da sola fra ' + (s.rxValore | 0) + ' s e passa in modo Dati (si riavvia)' : f === 2 ? 'La scheda si riavvia in modo Dati: 10-15 s, il Bluetooth si ricollega da solo' : f === 3 ? 'Scheda pronta in modo Dati, aspetto ' + da + '...' : (s.rxValore | 0) + '%'));
      if (f === 4) { var rb = el('div', 'rb'), bi = el('i'); bi.style.width = Math.min(100, s.rxValore | 0) + '%'; rb.appendChild(bi); c.appendChild(rb); }
      if (f === 1) {
        var bt = el('div', 'rbt'), ok = el('button', '', 'Accetta'), no = el('button', 'no', 'Annulla');
        ok.addEventListener('click', function () { BT.comando('AVVISO SI'); }); no.addEventListener('click', function () { BT.comando('AVVISO NO'); });
        bt.appendChild(ok); bt.appendChild(no); c.appendChild(bt);
      }
    });
  }
  BT.onStato(aggiornaRx); BT.onStato(mapOnStato); setInterval(aggiornaRx, 1000);
  // Copia negli appunti (senza rete): prima l'API del browser, poi il vecchio modo con la selezione del testo
  function copia(testo, pre) {
    function ripiego() {
      try { var ta = document.createElement('textarea'); ta.value = testo; ta.style.cssText = 'position:fixed;left:0;top:0;opacity:0'; document.body.appendChild(ta); ta.focus(); ta.select(); var ok = document.execCommand('copy'); ta.remove(); if (ok) { toast('Diario copiato: incollalo in un messaggio'); return; } } catch (e) { /* ripiego fallito */ }
      try { var r = document.createRange(); r.selectNodeContents(pre); var sel = window.getSelection(); sel.removeAllRanges(); sel.addRange(r); } catch (e) { /* niente selezione */ }
      toast('Non riesco a copiare: il testo e\' selezionato, usa Copia del telefono');
    }
    if (navigator.clipboard && navigator.clipboard.writeText) navigator.clipboard.writeText(testo).then(function () { toast('Diario copiato: incollalo in un messaggio'); }, ripiego); else ripiego();
  }
  // ----- diario dell'app (22/12/2026: non e' piu' solo del Bluetooth, ha una voce sua nel menu)
  async function diarioDlg() {
    if (!BT.disponibile) { modal('Diario', el('div', 'muted', 'Il diario c\'e\' solo nell\'app per Android.'), [{ label: 'Chiudi' }]); return; }
    var body = el('div'), pre = el('pre', 'log', ''), testo = '';
    pre.style.cssText = 'max-height:52vh;overflow:auto;font-size:11px;white-space:pre-wrap;text-align:left;user-select:text;-webkit-user-select:text';
    async function carica() { try { testo = await BT.diario(); } catch (e) { testo = 'diario non leggibile: ' + (e && e.message || e); } pre.textContent = testo || '(vuoto)'; pre.scrollTop = pre.scrollHeight; }
    body.appendChild(el('div', 'muted', 'Le ultime righe in fondo. Il diario resta anche se l\'app si riavvia (circa gli ultimi 60 kB).'));
    body.appendChild(pre); await carica();
    modal('Diario', body, [
      { label: 'Chiudi' },
      { label: 'Svuota', keep: true, fn: async function () { try { await BT.diarioSvuota(); } catch (e) { /* niente da svuotare */ } await carica(); } },
      { label: 'Aggiorna', keep: true, fn: carica },
      { label: 'Copia ultime 150', cls: 'p', keep: true, fn: function () { copia(testo.split('\n').slice(-150).join('\n'), pre); } }
    ]);
  }

  // ----- posizione (3c2): GPS del telefono (principale) e locatore (riserva), come la vecchia app
  function meshcomDlg() {
    var body = el('div'), lab = el('label'), cb = document.createElement('input'); cb.type = 'checkbox'; cb.checked = meshcomOn(); cb.id = 'mc'; cb.style.marginRight = '8px';
    lab.appendChild(cb); lab.appendChild(document.createTextNode('Messaggi compatibili MeshCom')); body.appendChild(lab);
    body.appendChild(el('div', 'muted', 'Solo lettere ASCII senza accenti, al massimo 150 caratteri. Vale per tutti i testi che scrivi.'));
    body.appendChild(el('div', 'muted', 'In preparazione: qui ci sara\' la configurazione dell\'escursione MeshCom per i messaggi.'));
    modal('MeshCom', body, [{ label: 'Chiudi', fn: function () { try { localStorage.setItem('vl_meshcom', cb.checked ? '1' : '0'); } catch (e) { /* senza memoria */ } } }]);
  }
  // ----- NODI VICINI (25/12/2026): la mobile chiede la lista al nodo che la sente (messaggio alla destinazione riservata «NODI», senza ACK); il nodo risponde con un messaggio «NODI CALL FREQ_KHZ LOCATORE8;...»
  // (i 6 piu' vicini a lei). L'app non lo mostra in chat: lo tiene e lo mostra qui, e ne fa i suggerimenti del campo «Via nodo» (che resta LIBERO).
  function locToLatLon(loc) {
    if (!/^[A-Ra-r]{2}\d\d([A-Xa-x]{2}(\d\d)?)?$/.test(loc)) return null;
    var L = loc.toUpperCase(), lon = (L.charCodeAt(0) - 65) * 20 - 180 + (+L[2]) * 2, lat = (L.charCodeAt(1) - 65) * 10 - 90 + (+L[3]), w = 2, h = 1;
    if (L.length >= 6) { w = 2 / 24; h = 1 / 24; lon += (L.charCodeAt(4) - 65) * w; lat += (L.charCodeAt(5) - 65) * h; }
    if (L.length === 8) { w /= 10; h /= 10; lon += (+L[6]) * w; lat += (+L[7]) * h; }
    return { lat: lat + h / 2, lon: lon + w / 2 };
  }
  function parseNodi(raw) {
    var r = (raw || '').split('\n'); if (r.length < 3) return null;
    var tx = r[2].trim(); if (tx !== 'NODI' && tx.indexOf('NODI ') !== 0) return null;
    var out = { ts: +r[0], da: r[1], nodi: [] };
    tx.slice(5).split(';').forEach(function (e) {
      var a = e.trim().split(/\s+/); if (a.length < 3 || !a[0]) return;
      var p = a[2] === '-' ? null : locToLatLon(a[2]); out.nodi.push({ call: a[0], khz: +a[1], loc: a[2], lat: p ? p.lat : null, lon: p ? p.lon : null });
    });
    return out;
  }
  var nodiIdSeq = 900000000;                                              // gli identificativi dell'app per le richieste di servizio: la pagina non li segue (onInvio li ignora)
  async function nodiDlg() {
    if (!BT.disponibile) { modal('Nodi', el('div', 'muted', 'Il collegamento con la scheda funziona solo nell\'app per Android.'), [{ label: 'Chiudi' }]); return; }
    var body = el('div'), st = el('div', 'muted'), lst = el('div');
    async function mostra() {
      lst.textContent = ''; var d = parseNodi(await BT.nodi());
      if (!d) { st.textContent = 'Nessuna lista ricevuta. Tocca «Chiedi ai nodi» e aspetta qualche secondo.'; return; }
      var u = BT.ultimo(), mia = (u.lat != null && u.lon != null) ? { lat: u.lat, lon: u.lon } : null, eta = Math.max(0, Math.round((Date.now() - d.ts) / 60000));
      st.textContent = 'Lista di ' + d.da + ', ' + (eta < 1 ? 'adesso' : eta + ' min fa') + (d.nodi.length ? '' : ': nessun nodo noto al nodo.');
      d.nodi.forEach(function (n) {
        var dist = (mia && n.lat != null) ? fmtD(distM(mia, n)) : '';
        var r = el('div', 'it'); r.appendChild(el('div', 'nm', n.call)); r.appendChild(el('div', 'muted', (n.khz ? (n.khz / 1000).toFixed(3) + ' MHz' : 'frequenza ?') + (n.lat != null ? ' \u00b7 ' + n.loc : ' \u00b7 posizione ?') + (dist ? ' \u00b7 ' + dist : '')));
        r.addEventListener('click', function () { if (cur) { $('v-call').value = n.call; viaMostra(true); viaMemSet(cur, n.call); } closeModal(); });
        lst.appendChild(r);
      });
    }
    body.appendChild(el('div', 'muted', 'I nodi che il nodo vicino conosce, i 6 piu\' vicini a te. Il campo «Via nodo» resta libero: qui puoi solo sceglierne uno.'));
    body.appendChild(st); body.appendChild(lst); await mostra();
    modal('Nodi', body, [{ label: 'Chiudi' }, { label: 'Chiedi ai nodi', cls: 'p', keep: true, fn: async function () {
      try { await window.VLBle.inviaMsg(++nodiIdSeq, 'NODI', 'NODI?', false, ''); st.textContent = 'Richiesta mandata: aspetto la risposta del nodo...'; } catch (e) { st.textContent = 'Richiesta non partita: ' + (e && e.message || e); return; }
      for (var i = 0; i < 30; i++) { await new Promise(function (r2) { setTimeout(r2, 1000); }); var d = parseNodi(await BT.nodi()); if (d && Date.now() - d.ts < 40000) { await mostra(); return; } }
      st.textContent = 'Nessuna risposta: nessun nodo ti sente, o e\' occupato. Riprova.';
    } }]);
  }
  // ----- LA MIA POSIZIONE (25/12/2026): locatore a 6 caratteri e coordinate nei tre formati, da leggere o copiare per comunicarle a terzi anche con altri mezzi (voce, SMS...). Funziona senza rete e senza mappa.
  function latLonToLoc(lat, lon) {
    var x = Math.min(359.999999, Math.max(0, lon + 180)), y = Math.min(179.999999, Math.max(0, lat + 90));
    var A = Math.floor(x / 20), B = Math.floor(y / 10); x -= 20 * A; y -= 10 * B;
    var c = Math.floor(x / 2), d = Math.floor(y); x -= 2 * c; y -= d;
    var e = Math.min(23, Math.floor(x / (2 / 24))), f = Math.min(23, Math.floor(y / (1 / 24)));
    return String.fromCharCode(65 + A, 65 + B) + c + d + String.fromCharCode(65 + e, 65 + f);
  }
  function fmtCoord(lat, lon) {
    var hn = lat >= 0 ? 'N' : 'S', he = lon >= 0 ? 'E' : 'W', a = Math.abs(lat), o = Math.abs(lon);
    function dm(v) { var g = Math.floor(v), m = +((v - g) * 60).toFixed(3); if (m >= 60) { g += 1; m = 0; } return g + '\u00b0 ' + m.toFixed(3) + '\u2032'; }
    function dms(v) { var g = Math.floor(v), t = (v - g) * 60, m = Math.floor(t), s = +((t - m) * 60).toFixed(1); if (s >= 60) { s = 0; m += 1; } if (m >= 60) { m = 0; g += 1; } return g + '\u00b0 ' + m + '\u2032 ' + s.toFixed(1) + '\u2033'; }
    return {
      dec: a.toFixed(5) + '\u00b0 ' + hn + '   ' + o.toFixed(5) + '\u00b0 ' + he,
      dm: dm(a) + ' ' + hn + '   ' + dm(o) + ' ' + he,
      dms: dms(a) + ' ' + hn + '   ' + dms(o) + ' ' + he
    };
  }
  async function miaPosizioneDlg() {
    var body = el('div'), BTu = BT.disponibile ? BT.ultimo() : {};
    try { if (BT.disponibile) { await BT.rileggi(); BTu = BT.ultimo(); } } catch (e) { /* senza stato aggiornato */ }
    function etaTxt(sec) { return sec < 90 ? sec + ' s' : sec < 5400 ? Math.round(sec / 60) + ' min' : Math.round(sec / 360) / 10 + ' ore'; }
    var lat = null, lon = null, fonte = '';
    if (BTu.lat != null && BTu.lon != null) { lat = BTu.lat; lon = BTu.lon; var eta = BTu.latEtaS | 0; fonte = 'GPS del telefono, ' + (eta < 5 ? 'adesso' : etaTxt(eta) + ' fa') + (eta > 120 ? ' (punto vecchio: il GPS non da\' un fix nuovo)' : ''); }
    else if (BTu.posLoc) { var pl = locToLatLon(BTu.posLoc); if (pl) { lat = pl.lat; lon = pl.lon; fonte = 'locatore impostato a mano (' + BTu.posLoc.toUpperCase() + '): il centro del quadrato'; } }
    if (lat == null) { body.appendChild(el('div', 'muted', 'Nessuna posizione: accendi il GPS del telefono e concedi il permesso (menu \u22ee \u2192 Posizione), oppure imposta un locatore a mano.')); modal('La mia posizione', body, [{ label: 'Chiudi' }]); return; }
    var loc = latLonToLoc(lat, lon), f = fmtCoord(lat, lon), righe = [['Locatore', loc, true], ['Gradi decimali', f.dec], ['Gradi e minuti decimali', f.dm], ['Gradi, minuti e secondi', f.dms]];
    var tutto = righe.map(function (r) { return r[0] + ': ' + r[1]; }).join('\n');
    righe.forEach(function (r) {
      var box = el('div', 'it'); box.appendChild(el('div', 'muted', r[0])); var v = el('div', 'nm', r[1]); if (r[2]) { v.style.fontSize = '34px'; v.style.letterSpacing = '3px'; v.style.fontWeight = '700'; } box.appendChild(v);
      box.addEventListener('click', function () { copia(r[1]); }); body.appendChild(box);
    });
    body.appendChild(el('div', 'muted', 'Fonte: ' + fonte + '. Tocca una riga per copiarla.'));
    function copia(t) { try { navigator.clipboard.writeText(t).then(function () { toast('Copiato'); }, function () { toast('Non riesco a copiare'); }); } catch (e) { toast('Non riesco a copiare'); } }
    modal('La mia posizione', body, [{ label: 'Chiudi' }, { label: 'Copia tutto', cls: 'p', keep: true, fn: function () { copia(tutto); } }]);
  }
  async function posizioneDlg() {
    if (!BT.disponibile) { modal('Posizione', el('div', 'muted', 'La posizione per la scheda funziona solo nell\'app per Android.'), [{ label: 'Chiudi' }]); return; }
    var body = el('div'), st = el('div', 'muted'), inp = document.createElement('input'), err = el('div', 'err');
    inp.placeholder = 'Locatore di riserva (per esempio JN53ml)'; inp.maxLength = 6; inp.autocapitalize = 'off'; inp.spellcheck = false; inp.style.marginTop = '10px';
    function etaTxt(sec) { return sec < 90 ? sec + ' s' : Math.round(sec / 60) + ' min'; }
    function nomeSorg(x, eta) { return x === 'gps' ? 'GPS del telefono' : x === 'gps_vecchio' ? 'ultimo punto GPS di ' + etaTxt(eta) + ' fa (il GPS non da\' un fix nuovo: la scheda tiene questo punto, niente locatore)' : x === 'locatore' ? 'locatore di riserva (non c\'e\' ancora stato un fix GPS)' : 'nessuna (scrivi il locatore o consenti il GPS)'; }
    function mostra() { var s = BT.ultimo(); st.textContent = 'Alla scheda va: ' + nomeSorg(s.posSorgente || 'nessuna', s.posEtaS) + '. Permesso di posizione: ' + (s.posPermesso ? 'dato' : 'non dato') + '. Il GPS e\' la fonte: se perde il fix si manda l\'ultimo punto vero (mai il centro del locatore, che farebbe saltare la traccia sulla mappa). Il locatore serve solo se dall\'apertura dell\'app non c\'e\' mai stato un fix. Nuovo punto se ci si muove di 25 m, rinfrescato ogni 60 s.'; if (document.activeElement !== inp && inp.value === '') inp.value = s.posLoc || ''; }
    BT.onStato(mostra); try { await BT.rileggi(); } catch (e) { /* senza stato aggiornato */ } mostra();
    body.appendChild(st); body.appendChild(inp); body.appendChild(err);
    modal('Posizione', body, [
      { label: 'Chiudi' },
      { label: 'Consenti il GPS', keep: true, fn: async function () { try { var p = await BT.permessi(); await BT.rileggi(); err.textContent = p.posizione ? '' : 'Permesso di posizione non dato.'; } catch (e) { err.textContent = String(e && e.message || e); } } },
      { label: 'Salva locatore', cls: 'p', keep: true, fn: async function () { try { await BT.locatore(inp.value); err.textContent = ''; toast(inp.value.trim() ? 'Locatore salvato' : 'Locatore tolto'); } catch (e) { err.textContent = String(e && e.message || e); } } }
    ]);
  }
  async function schedaBt() {
    if (!BT.disponibile) { modal('Scheda Bluetooth', el('div', 'muted', 'Il collegamento con la scheda funziona solo nell\'app per Android. Qui (anteprima nel browser) non c\'e\'.'), [{ label: 'Chiudi' }]); return; }
    var body = el('div'), st = el('div', 'muted'), lista = el('div');
    body.appendChild(st); body.appendChild(lista);
    function mostra() { var s = BT.ultimo(); st.textContent = 'Stato: ' + (STATI[s.stato] || s.stato) + (s.dettaglio ? ' (' + s.dettaglio + ')' : '') + (s.addr ? ' \u00b7 scheda ' + (s.nome || '') + ' ' + s.addr : ' \u00b7 nessuna scheda scelta') + (s.mtu ? ' \u00b7 MTU ' + s.mtu : '') + (s.ricolleghi ? ' \u00b7 ricollegamenti ' + s.ricolleghi : ''); aggiornaConn(); }
    BT.onStato(mostra); mostra();
    var cercando = false;
    async function cerca() {
      if (cercando) return; cercando = true; lista.textContent = ''; lista.appendChild(el('div', 'muted', 'Cerco le schede VoLoRa V3 (6 secondi)...'));
      try {
        var p = await BT.permessi(); if (!p.bluetooth) { lista.textContent = ''; lista.appendChild(el('div', 'err', 'Senza il permesso Bluetooth non si possono cercare le schede.')); cercando = false; return; }
        var r = await BT.cerca(); lista.textContent = '';
        if (!r.length) lista.appendChild(el('div', 'muted', 'Nessuna scheda trovata. Accendila, avvicinala e chiudi l\'altra app VoLoRa V3 (la scheda parla con un telefono solo).'));
        r.forEach(function (x) { lista.appendChild(item(x.nome || 'Scheda senza nome', x.addr + ' \u00b7 segnale ' + x.rssi + ' dBm', async function () { try { await BT.scegli(x.addr, x.nome); toast('Collego ' + (x.nome || x.addr)); } catch (e) { toast('Non riuscito: ' + (e && e.message || e)); } })); });
      } catch (e) { lista.textContent = ''; lista.appendChild(el('div', 'err', 'Ricerca non riuscita: ' + (e && e.message || e))); }
      cercando = false;
    }
    modal('Scheda Bluetooth', body, [
      { label: 'Chiudi' },
      { label: 'Scollega', keep: false, fn: async function () { try { await BT.scollega(); } catch (e) { toast(String(e && e.message || e)); } } },
      { label: 'Cerca schede', cls: 'p', keep: true, fn: cerca }
    ]);
  }
  // ----- aggiornare l'app (extra: serve Internet solo ora, l'app per lavorare non ne ha bisogno)
  var aggiornando = false, aggInfo = null;
  async function aggiornaApp() {
    var v = {}; try { v = await BT.versione(); } catch (e) { /* senza versione */ }
    var body = el('div'), info = el('div', 'muted', 'Versione installata: ' + (v.nome || '?') + '. Scarica l\'ultima versione da Internet (circa 4 MB) e la installa sopra questa. Chat, messaggi e scheda scelta restano. Serve Internet solo adesso: l\'app per lavorare non ne ha bisogno.');
    aggInfo = el('div', 'muted'); aggInfo.style.marginTop = '8px';
    body.appendChild(info); body.appendChild(aggInfo);
    modal('Aggiorna l\'app', body, [{ label: 'Chiudi' }, { label: 'Aggiorna ora', cls: 'p', keep: true, fn: function () {
      if (aggiornando) return; aggiornando = true; aggInfo.textContent = 'Parto...';
      BT.aggiorna(function (e) {
        aggInfo.textContent = e.messaggio + (e.fase === 'scarico' && e.percento ? ' \u00b7 ' + e.percento + '%' : '');
        if (e.fase === 'errore' || e.fase === 'fatto') aggiornando = false;
        if (e.fase === 'errore') aggInfo.textContent += '. Se Android lo chiede, consenti a VoLoRa Chat di installare app, poi riprova.';
      }).catch(function (x) { aggiornando = false; aggInfo.textContent = 'Non riuscito: ' + (x && x.message || x); });
    } }]);
  }
  async function exportAll() { var t = await S.exportAll(); var d = new Date(); download('volora-chat-' + d.getFullYear() + pad(d.getMonth() + 1) + pad(d.getDate()) + '.json', 'application/json', new TextEncoder().encode(t).buffer); toast('Esportazione pronta'); }
  $('imp').addEventListener('change', async function () {
    var f = $('imp').files[0]; $('imp').value = ''; if (!f) return;
    try { var r = await S.importAll(await f.text()); toast('Importati ' + r.added + ' messaggi' + (r.skipped ? ', ' + r.skipped + ' gia\' presenti' : '')); await renderList(); }
    catch (e) { toast('Importazione non riuscita: ' + e.message); }
  });
  function newChat() {
    var inp = document.createElement('input'); inp.placeholder = 'Nominativo (per esempio IZ5FSN)'; inp.maxLength = 12; inp.autocapitalize = 'characters'; inp.spellcheck = false;
    var err = el('div', 'err'), body = el('div'); body.appendChild(inp); body.appendChild(err);
    modal('Nuova chat', body, [{ label: 'Annulla' }, { label: 'Apri', cls: 'p', keep: true, fn: async function () {
      var k = R.norm(inp.value); if (!/^[A-Z0-9]{1,3}[0-9][A-Z0-9/]{1,8}$/.test(k) && k !== 'CQ') { err.textContent = 'Nominativo non valido (3-12 caratteri: lettere, cifre e /).'; return; }
      closeModal(); await S.ensureChat(k); await openChat(k);
    } }]);
    setTimeout(function () { inp.focus(); }, 50);
  }
  $('newchat').addEventListener('click', newChat);

  async function loadSample() {
    var now = Date.now(), min = 60000, rnd = function (n, seed) { var u = new Uint8Array(n), s = seed; for (var i = 0; i < n; i++) { s = (s * 1103515245 + 12345) & 0x7fffffff; u[i] = s >> 8 & 255; } return u; };
    await S.addMessage({ dir: 'in', kind: 'voice', from: 'IZ5FSN', to: 'IU5HJU', dur: 18, crc: 1001, ts: now - 6 * min, meta: { rung: 7, rssi: -118, snr: 6, distKm: 8.1 } }, rnd(18 * VOICE_BPS, 1));
    await S.addMessage({ dir: 'out', kind: 'voice', to: 'IZ5FSN', dur: 25, state: 'delivered', ts: now - 4 * min }, rnd(25 * VOICE_BPS, 2));
    await S.addMessage({ dir: 'in', kind: 'file', from: 'IZ5FSN', to: 'IU5HJU', name: 'percorso-sabato.gpx', mime: 'application/gpx+xml', crc: 1002, ts: now - 2 * min, meta: { rung: 7, rssi: -116 } }, rnd(1240, 3));
    await S.addMessage({ dir: 'out', kind: 'text', to: 'IZ5FSN', text: 'Arrivo tra 10 minuti', state: 'sent', ts: now - 1 * min });
    await S.addMessage({ dir: 'in', kind: 'voice', from: 'IK5PWR', to: 'CQ', dur: 9, crc: 1003, ts: now - 30 * min, meta: { rung: 5, rssi: -104, snr: 9 } }, rnd(9 * VOICE_BPS, 4));
    await S.addMessage({ dir: 'out', kind: 'text', to: 'IU5SEK/N', text: 'Sono a Vinci', state: 'delivered', ts: now - 86400000 + 3 * min });
    await S.addMessage({ dir: 'out', kind: 'voice', to: 'IK5PWR', dur: 22, state: 'failed', ts: now - 86400000 }, rnd(22 * VOICE_BPS, 5));
    await S.addMessage({ dir: 'in', kind: 'voice', from: 'IU5HJU/N', to: 'IU5HJU', dur: 30, crc: 1004, ts: now - 3 * 86400000, meta: { rung: 5, rssi: -101, snr: 10 } }, rnd(30 * VOICE_BPS, 6));
    toast('Esempio caricato'); await renderList();
  }

  (async function init() {
    soloNodoBanner();                                  // l'avviso «PROVA» se «solo via nodo» e' acceso (salvato nell'app)
    try { S = await VLStore.open(); S.persist(); } catch (e) { $('list').textContent = ''; var x = el('div', 'empty'); x.appendChild(el('b', '', 'Memoria non disponibile')); x.appendChild(el('div', '', String(e && e.message || e))); $('list').appendChild(x); return; }
    if (window.VLBle && window.VLBle.disponibile) { try { var vv = await window.VLBle.versione(); $('ver').textContent = 'versione ' + vv.nome; } catch (e) { /* senza versione */ } } else $('ver').textContent = 'anteprima';
    // Arrivi dalla radio (3b2): il servizio nativo li riassembla e li mette nella cassetta; qui si scrivono nella memoria delle chat e si tolgono dalla cassetta
    if (window.VLBle && window.VLBle.disponibile) {
      var draining = false;
      var drena = async function () {
        if (draining) return; draining = true;
        try {
          var arr = await window.VLBle.inbox(), me = (window.VLBle.ultimo().schedaCall || ''); arr.sort(function (x, y) { return x.n - y.n; });       // in ordine di arrivo (il nome dei file si ordina come testo: 10 prima di 9)
          for (var i = 0; i < arr.length; i++) {
            var a = arr[i], ab = await window.VLBle.inboxDati(a.n), m = { dir: 'in', kind: a.tipo, from: a.da, to: a.a || me, chat: (R.norm(a.a) === 'CQ') ? 'CQ' : (R.norm(a.da) || 'CQ'), crc: a.crc, ts: a.ts, size: a.size, meta: {} };
            if (a.rssi != null) { m.meta.rssi = a.rssi; m.meta.snr = a.snr; }
            if (a.rung != null) m.meta.rung = a.rung;                  // messaggio corto: gradino della prima copia sentita
            if (a.route) m.meta.route = a.route;                       // percorso del messaggio (27/12/2026): 1 diretto, 2 ripetuto da un nodo, 3 entrambi
            if (a.tipo === 'percorso') {                               // lo stesso messaggio e' arrivato anche per l'altro percorso: si aggiorna la bolla gia' salvata
              var ms = await S.findByDk(R.dedupeKey(a.da, a.crc, a.size)); if (ms.length) { var mm = ms[ms.length - 1]; await S.updateMessage(mm.id, { meta: { route: a.route } }); }
              await window.VLBle.inboxTogli(a.n); continue;
            }
            if (a.tipo === 'text') { m.text = new TextDecoder().decode(ab); await S.addMessage(m); }
            else { if (a.tipo === 'file') { m.name = 'ricevuto-' + a.n + '.bin'; m.mime = 'application/octet-stream'; } await S.addMessage(m, ab); }
            await window.VLBle.inboxTogli(a.n);
          }
          if (arr.length) { await renderList(); if (cur) await openChat(cur); }
        } catch (e) { toast('Arrivo non salvato: ' + (e && e.message || e)); }
        draining = false;
      };
      window.VLBle.onArrivo(drena); drena();
    }
    window.VLCHAT = { mapDbg: function () { return JSON.stringify({ bg: mapBg, note: mapNote, mode: mapMode, tileOk: tileOk, tileErr: tileErr, follow: mapFollow, free: !!mapFree, pts: mapPts.length, stz: mapStz.length, pack: !!mapPack, online: navigator.onLine, seq: renderMap.seq }); }, openMap: openMap, mapFollow: function () { return mapFollow; }, mapBg: function () { return mapBg; }, mapNote: function () { return mapNote; }, mapXY: function (call) { var p = mapStz.filter(function (x) { return x.call === call; })[0]; return p && mapView ? mapView.px(p) : null; }, openMedia: openMedia, openZoom: openZoom, store: S, openChat: openChat, renderList: renderList, loadSample: loadSample };      // loadSample: solo per le prove di pagina (la voce di menu e' stata tolta il 23/12/2026)
    await renderList();
  })();
})();
