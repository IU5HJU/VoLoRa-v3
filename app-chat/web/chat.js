// VoLoRa Chat: ANTEPRIMA della schermata principale (dati finti, nessun Bluetooth, nessuna scheda). Serve a vedere e provare l'aspetto sul telefono; si sostituira' a pezzi con le funzioni vere.
(function () {
  'use strict';
  var $ = function (id) { return document.getElementById(id); };
  var VOICE_BPS = 150;            // Codec2 1200: 6 byte per frame da 40 ms = 150 byte al secondo
  var MAX_S = 30;
  var RATE_BPS = 3200;            // velocita' netta ideale di R7, solo per la stima mostrata

  var chats = [
    { id: 'iz5fsn', name: 'IZ5FSN', av: 'IZ', cls: '', sub: 'Firenze \u00b7 8,1 km \u00b7 sentito 2 min fa', via: 'via nodo IU5SEK/N', unread: 2, t: '10:46', msgs: [
      { d: 'Oggi' },
      { k: 'v', dir: 'in', dur: 18, meta: 'R7 \u00b7 \u2212118 dBm \u00b7 SNR 6', t: '10:42' },
      { k: 'v', dir: 'out', dur: 25, bytes: 3750, st: 'ok', t: '10:44' },
      { k: 'v', dir: 'in', dur: 14, partial: '14 s su 22 s', t: '10:45' },
      { k: 't', dir: 'out', text: 'Arrivo tra 10 minuti', st: 'w', t: '10:47' }
    ] },
    { id: 'cq', name: 'CQ \u00b7 tutti', av: 'CQ', cls: 'g', sub: 'chat di gruppo', via: 'CQ di gruppo', unread: 0, t: '10:31', msgs: [
      { d: 'Oggi' }, { k: 'v', dir: 'in', from: 'IK5PWR', dur: 9, meta: 'R5 \u00b7 \u2212104 dBm \u00b7 SNR 9', t: '10:31' }
    ] },
    { id: 'sek', name: 'IU5SEK/N', av: 'N', cls: 'n', sub: 'nodo \u00b7 Vinci', via: 'via nodo', unread: 0, t: 'ieri', badge: 'via nodo', msgs: [
      { d: 'Ieri' }, { k: 't', dir: 'out', text: 'Sono a Vinci', st: 'ok', t: '18:20' }
    ] },
    { id: 'pwr', name: 'IK5PWR', av: 'IK', cls: '', sub: 'Montelupo \u00b7 22 km', via: 'diretto', unread: 0, t: 'ieri', msgs: [
      { d: 'Ieri' }, { k: 'v', dir: 'out', dur: 22, bytes: 3300, st: 'x', t: '17:02' }
    ] },
    { id: 'hju', name: 'IU5HJU/N', av: 'IU', cls: '', sub: 'nodo \u00b7 Lamporecchio', via: 'via nodo', unread: 0, t: 'sab', msgs: [
      { d: 'Sabato' }, { k: 'v', dir: 'in', dur: 30, meta: 'R5 \u00b7 \u2212101 dBm \u00b7 SNR 10', t: '12:10' }
    ] }
  ];
  var cur = null;

  function mmss(s) { s = Math.round(s); return Math.floor(s / 60) + ':' + ('0' + (s % 60)).slice(-2); }
  function kb(b) { return (b / 1000).toFixed(1).replace('.', ',') + ' kB'; }
  function wave(el, n, played, seed) {
    var s = seed || 7; el.textContent = '';
    for (var i = 0; i < n; i++) { s = (s * 1103515245 + 12345) & 0x7fffffff; var b = document.createElement('i'); b.style.height = (6 + s % 22) + 'px'; if (i < played) b.className = 'p'; el.appendChild(b); }
  }
  function el(tag, cls, html) { var e = document.createElement(tag); if (cls) e.className = cls; if (html != null) e.innerHTML = html; return e; }
  function tick(st) { return st === 'ok' ? '<span class="tick">\u2713\u2713</span>' : st === 'w' ? '<span class="tick w">\u2713</span>' : st === 'x' ? '<span class="tick x">!</span>' : ''; }

  function last(c) {
    var m = null; for (var i = c.msgs.length - 1; i >= 0; i--) if (!c.msgs[i].d) { m = c.msgs[i]; break; }
    if (!m) return '';
    var who = m.from ? m.from + ': ' : '';
    if (m.k === 'v') return who + '\ud83c\udfa4 ' + mmss(m.dur) + (m.st === 'x' ? ' \u00b7 non consegnato' : '');
    return who + m.text;
  }
  function renderList() {
    var box = $('list'); box.textContent = '';
    chats.forEach(function (c) {
      var it = el('div', 'it');
      it.innerHTML = '<div class="av ' + c.cls + '">' + c.av + '</div><div class="m"><div class="l1"><b>' + c.name + (c.badge ? '<span class="chip">' + c.badge + '</span>' : '') + '</b><span class="t">' + c.t + '</span></div><div class="l2"><span>' + last(c) + '</span>' + (c.unread ? '<span class="bd">' + c.unread + '</span>' : '<span></span>') + '</div></div>';
      it.addEventListener('click', function () { openChat(c); });
      box.appendChild(it);
    });
  }
  function bubble(m) {
    if (m.d) return el('div', 'day', m.d);
    var b = el('div', 'b ' + m.dir);
    if (m.k === 'v') {
      var vm = el('div', 'vm'), p = el('button', 'play', '<svg viewBox="0 0 10 12"><path d="M0 0l10 6-10 6z"/></svg>'); p.setAttribute('aria-label', 'Riproduci');
      var w = el('div', 'wv'); wave(w, 26, m.st === 'ok' ? 9 : 0, m.dur * 7 + 3);
      vm.appendChild(p); vm.appendChild(w); vm.appendChild(el('div', 'dur', mmss(m.dur))); b.appendChild(vm);
      if (m.sending != null) {
        b.appendChild(el('div', 'prog', '<i style="width:' + m.sending + '%"></i>'));
        b.appendChild(el('div', 'meta', '<span>in invio \u00b7 R7 \u00b7 ' + kb(m.bytes * m.sending / 100) + ' di ' + kb(m.bytes) + '</span><span class="x">\u2715 annulla</span>'));
      } else if (m.partial) {
        b.appendChild(el('div', 'meta', '<span class="warn">\u26a0 incompleto: ' + m.partial + '</span><span>' + m.t + '</span>'));
      } else {
        b.appendChild(el('div', 'meta', '<span>' + (m.dir === 'in' ? (m.from ? m.from + ' \u00b7 ' : '') + (m.meta || '') : kb(m.bytes) + ' \u00b7 Codec2 1200' + (m.st === 'x' ? ' \u00b7 <span class="x">non consegnato \u00b7 Riprova</span>' : '')) + '</span><span>' + m.t + ' ' + tick(m.st) + '</span>'));
      }
    } else {
      b.appendChild(el('div', '', m.text.replace(/</g, '&lt;')));
      b.appendChild(el('div', 'meta', '<span>testo</span><span>' + m.t + ' ' + tick(m.st) + '</span>'));
    }
    return b;
  }
  function renderChat() {
    var box = $('msgs'); box.textContent = '';
    cur.msgs.forEach(function (m) { box.appendChild(bubble(m)); });
    box.scrollTop = box.scrollHeight;
  }
  function show(id) { ['s-list', 's-chat'].forEach(function (s) { $(s).classList.toggle('on', s === id); }); }
  function openChat(c) {
    cur = c; c.unread = 0;
    $('c-av').className = 'av ' + c.cls; $('c-av').textContent = c.av; $('c-name').textContent = c.name; $('c-sub').textContent = c.sub; $('via-b').textContent = c.via;
    renderChat(); show('s-chat');
  }
  $('back').addEventListener('click', function () { renderList(); show('s-list'); });
  window.addEventListener('popstate', function () { if ($('s-chat').classList.contains('on')) { renderList(); show('s-list'); } });

  function now() { var d = new Date(); return ('0' + d.getHours()).slice(-2) + ':' + ('0' + d.getMinutes()).slice(-2); }
  function push(m) { cur.msgs.push(m); cur.t = m.t; renderChat(); }
  // invio finto: l'avanzamento scorre e poi diventa «consegnato» (nessun dato esce dal telefono)
  function fakeSend(m) {
    m.sending = 0; var iv = setInterval(function () { m.sending += 10; if (m.sending >= 100) { clearInterval(iv); delete m.sending; m.st = 'ok'; } if ($('s-chat').classList.contains('on')) renderChat(); }, 350);
  }
  $('txt').addEventListener('keydown', function (e) {
    if (e.key !== 'Enter' || !$('txt').value.trim() || !cur) return;
    push({ k: 't', dir: 'out', text: $('txt').value.trim(), st: 'w', t: now() }); $('txt').value = '';
  });

  // registrazione: si tiene premuto il microfono (massimo 30 s), si scorre a sinistra per annullare, si rilascia per inviare. Il suono non si registra: e' solo l'aspetto.
  var rec = null;
  function recUpdate() {
    var s = (Date.now() - rec.t0) / 1000; if (s >= MAX_S) { s = MAX_S; recStop(true); return; }
    $('rec-t').textContent = mmss(s);
    wave($('rec-wv'), 34, Math.min(34, Math.round(s)), Math.round(s * 11) + 5);
    var bytes = Math.round(s * VOICE_BPS);
    $('rec-est').textContent = 'Codec2 1200: circa ' + kb(bytes) + ' \u00b7 a R7 si trasmette in circa ' + Math.max(1, Math.round(bytes * 8 / RATE_BPS)) + ' s (ideale)';
  }
  function recStart(e) {
    if (rec || !cur) return; e.preventDefault();
    rec = { t0: Date.now(), x0: e.clientX, cancel: false };
    try { $('mic').setPointerCapture(e.pointerId); } catch (x) { /* anteprima */ }
    $('mic').classList.add('on'); $('rec').hidden = false; $('txt').style.visibility = 'hidden';
    recUpdate(); rec.iv = setInterval(recUpdate, 200);
  }
  function recMove(e) { if (rec) rec.cancel = e.clientX - rec.x0 < -90; }
  function recStop(send) {
    if (!rec) return; clearInterval(rec.iv);
    var s = Math.min(MAX_S, (Date.now() - rec.t0) / 1000), cancel = rec.cancel; rec = null;
    $('mic').classList.remove('on'); $('rec').hidden = true; $('txt').style.visibility = '';
    if (!send || cancel || s < 0.5) return;
    var m = { k: 'v', dir: 'out', dur: Math.round(s), bytes: Math.round(s * VOICE_BPS), st: 'w', t: now() };
    push(m); fakeSend(m);
  }
  $('mic').addEventListener('pointerdown', recStart);
  $('mic').addEventListener('pointermove', recMove);
  $('mic').addEventListener('pointerup', function () { recStop(true); });
  $('mic').addEventListener('pointercancel', function () { recStop(false); });
  window.addEventListener('contextmenu', function (e) { e.preventDefault(); });

  window.VLCHAT = { chats: chats, openChat: openChat, mmss: mmss };
  renderList();
})();
