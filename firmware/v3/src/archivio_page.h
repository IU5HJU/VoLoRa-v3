// GENERATO da tools/gen_nodo_page.py da firmware/v3/web/archivio.html: non modificare a mano.
// La pagina dell'archivio delle foto e dei file sulla SD, a parte (main_nodo.cpp): non legge niente da sola.
#pragma once

static const char kArchivioPage[] = R"HTML(<!doctype html>
<html lang="it"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>VoLoRa V3: archivio del nodo</title>
<style>
body{font-family:system-ui,sans-serif;max-width:34rem;margin:0 auto;padding:1rem;background:#fff;color:#14181f}
@media(prefers-color-scheme:dark){body{background:#12161b;color:#e6eaee}input{background:#1a2028;color:#e6eaee;border-color:#2d3641}}
label{display:block;margin-top:.8rem;font-weight:600}
select{font:inherit;padding:.5rem;width:100%;box-sizing:border-box;margin-top:.2rem;border:1px solid #9aa5b1;border-radius:.3rem}
input{font:inherit;padding:.5rem;width:100%;box-sizing:border-box;margin-top:.2rem;border:1px solid #9aa5b1;border-radius:.3rem}
input[type=checkbox]{width:auto;margin-right:.5rem}
button{font:inherit;padding:.6rem;width:100%;margin-top:1rem;background:#0b5ed7;color:#fff;border:0;border-radius:.4rem}
button:disabled{background:#8a94a3}
h1{font-size:1.4rem}h2{font-size:1.1rem;margin:1.5rem 0 0;padding-top:.6rem;border-top:2px solid #cfd4db}
.hint{color:#667;font-size:.85rem;margin:.2rem 0 0}
#st{margin-top:1rem;padding:.6rem;border-radius:.4rem}
#st.ok{background:#d9f2e0;color:#14532d}#st.err{background:#fde2e2;color:#7f1d1d}#st.wait{background:#e6eaee;color:#14181f}
#stato{padding:.6rem;border-radius:.4rem;background:#eef2f7;color:#14181f}
h3{font-size:1rem;margin:1rem 0 0}
#drop{margin-top:.6rem;padding:1.2rem .6rem;border:2px dashed #9aa5b1;border-radius:.5rem;text-align:center}
#drop.over{border-color:#0b5ed7;background:#e8f0fe;color:#14181f}
.sdc{display:flex;gap:.6rem;align-items:flex-start;margin-top:.5rem;padding:.5rem;border:1px solid #cfd4db;border-radius:.4rem;cursor:grab}
.sdc .th{flex:0 0 72px;height:72px;border-radius:.3rem;background:#eef2f7;color:#14181f;display:flex;align-items:center;justify-content:center;overflow:hidden;font-size:.8rem;text-align:center}
.sdc .th img{width:72px;height:72px;object-fit:cover}
.sdc .info{flex:1;min-width:0;font-size:.9rem;overflow-wrap:anywhere}
.sdc pre{margin:.3rem 0 0;white-space:pre-wrap;max-height:6rem;overflow:auto;font-size:.8rem;background:#eef2f7;color:#14181f;padding:.3rem;border-radius:.3rem}
.sdc a,.sdc button.lnk{font:inherit;display:inline-block;width:auto;margin:.3rem .6rem 0 0;padding:0;background:none;color:#0b5ed7;border:0;text-decoration:underline;cursor:pointer}
button.sec{background:#5b6573}
button.danger{background:none;color:#b42318}
</style></head><body>
<h1>VoLoRa V3: archivio del nodo</h1>
<p><a href="/">← Impostazioni del nodo</a></p>
<p class="hint">Questa pagina non legge niente dalla SD da sola. Premi «Leggi l'elenco»: vedi nome, dimensione e mittente. Le anteprime si caricano <strong>una per volta, solo se le chiedi</strong>. «Elimina» toglie l'oggetto dalla SD (per le foto mandate per prova).</p>
<button type="button" id="sdrefresh">Leggi l'elenco</button>
<div id="sd">
<p class="hint" id="sdst">Elenco non ancora letto: premi «Leggi l'elenco».</p>
<div id="drop" tabindex="0">Trascina qui i file da mettere sulla SD<br><span class="hint">oppure <button type="button" class="sec" id="sdpick" style="width:auto;display:inline;margin:0;padding:.2rem .6rem">scegli dal computer</button></span></div>
<input id="sdfile" type="file" multiple hidden>
<label style="font-weight:400"><input type="checkbox" id="sdresize"> ridimensiona le foto prima di caricarle, al massimo <input id="sdmax" type="number" min="2" max="64" value="10" style="width:4.5rem;display:inline"> kB</label>
<p class="hint">Come nel telefono: la foto si rimpicciolisce (lato fino a 320 punti) e si ricomprime in JPEG finché sta nei kB scelti. Si risparmia spazio sulla SD e tempo di caricamento; un file che non è una foto resta com'è.</p>
<p id="sdmsg" class="hint"></p>
<h3>Arrivati dalla radio</h3>
<div id="sdobj"></div>
<h3>Caricati da qui</h3>
<div id="sdup"></div>

<p class="hint">Foto, testi e file arrivati dalla radio stanno nell'archivio del nodo (non si cancellano da qui). I file trascinati sulla pagina restano sulla SD in una cartella a parte: non vanno in radio. Per scaricare si può anche <strong>trascinare una voce fuori dalla pagina</strong> (Chrome). Il tipo si riconosce dal contenuto; HTML e SVG non vengono mai mostrati.</p>
</div>
<script>
const $ = id => document.getElementById(id);
// ---- archivio della SD: vedere, scaricare, caricare con trascina e rilascia (13/12/2026)
const SD_MAX = 8 * 1024 * 1024;
const fmtB = n => n < 1024 ? n + ' B' : n < 1048576 ? (n / 1024).toFixed(1) + ' kB' : (n / 1048576).toFixed(1) + ' MB';
const sdSay = (t, cls) => { $('sdmsg').textContent = t; $('sdmsg').className = 'hint ' + (cls || ''); };
const KIND = { 0: 'testo', 1: 'file', 2: 'immagine' };
// Le anteprime si caricano UNA alla volta (il nodo ha poca memoria: sei richieste insieme alla SD non le regge) e un errore si legge nel riquadro invece di restare vuoto.
const sdQ = []; let sdBusy = false, sdGen = 0;
function sdPump() {
  if (sdBusy || !sdQ.length) return; sdBusy = true;
  const job = sdQ.shift();
  const done = () => { sdBusy = false; sdPump(); };
  if (job.gen !== sdGen) { done(); return; }
  job.run().catch(() => {}).then(done);
}
function sdLater(run) { sdQ.push({ gen: sdGen, run }); sdPump(); }
function sdCard(it, own) {
  const url = own ? '/api/sd/file?c=' + encodeURIComponent(it.nome) : '/api/sd/file?o=' + it.id;
  const fname = own ? it.nome : ((it.da || 'oggetto') + '_' + it.id + '.' + it.ext).replace(/[^A-Za-z0-9._-]/g, '_');
  const card = document.createElement('div'); card.className = 'sdc'; card.draggable = true; card.dataset.url = url;
  card.addEventListener('dragstart', ev => { try { ev.dataTransfer.setData('DownloadURL', it.mime.split(';')[0] + ':' + fname + ':' + new URL(url + '&scarica=1', location.href).href); } catch (e) { /* il browser non lo permette */ } });
  const th = document.createElement('div'); th.className = 'th'; let previewBtn = null;
  const info = document.createElement('div'); info.className = 'info';
  if (it.mime.startsWith('image/')) {
    th.textContent = 'foto';
    const pv = document.createElement('button'); pv.type = 'button'; pv.className = 'lnk'; pv.textContent = 'Anteprima';           // la foto si legge dalla SD SOLO se lo chiedi
    pv.addEventListener('click', () => {
      pv.disabled = true; pv.textContent = 'carico…'; th.textContent = '…';
      sdLater(async () => {
        try {
          const r = await fetch(url); if (!r.ok) throw new Error('HTTP ' + r.status);
          const b = await r.blob(), im = document.createElement('img'), u = URL.createObjectURL(b);
          im.alt = fname; im.onerror = () => { th.textContent = 'immagine non leggibile'; };
          im.onload = () => { th.textContent = ''; th.appendChild(im); pv.remove(); };
          im.src = u;
        } catch (e) { th.textContent = 'non si carica (' + e.message + ')'; pv.disabled = false; pv.textContent = 'Riprova'; }
      });
    });
    previewBtn = pv;
  }
  else if (it.mime.startsWith('text/')) { th.textContent = 'testo'; }
  else th.textContent = it.ext.toUpperCase();
  const t = document.createElement('div');
  t.textContent = own ? it.nome : ('#' + it.id + (it.da ? ' da ' + it.da : '') + (it.a && it.a !== it.da ? ' per ' + it.a : '') + (KIND[it.tipo] ? ' · ' + KIND[it.tipo] : ''));
  const sz = document.createElement('div'); sz.className = 'hint'; sz.textContent = fmtB(it.dim) + ' · ' + it.mime.split(';')[0];
  info.append(t, sz);
  if (it.mime.startsWith('text/') && it.dim <= 65536) {
    const pre = document.createElement('pre'); pre.hidden = true; info.appendChild(pre);
    const rd = document.createElement('button'); rd.type = 'button'; rd.className = 'lnk'; rd.textContent = 'Leggi il testo';
    rd.addEventListener('click', () => { rd.disabled = true; pre.hidden = false; pre.textContent = '…'; sdLater(async () => { try { const r = await fetch(url); if (!r.ok) throw new Error('HTTP ' + r.status); const x = await r.text(); pre.textContent = x.length > 400 ? x.slice(0, 400) + '…' : x; rd.remove(); } catch (e) { pre.textContent = 'non si legge (' + e.message + ')'; rd.disabled = false; } }); });
    previewBtn = rd;
  }
  const open = document.createElement('a'); open.href = url; open.target = '_blank'; open.rel = 'noopener'; open.textContent = 'Apri';
  const dl = document.createElement('a'); dl.href = url + '&scarica=1'; dl.download = fname; dl.textContent = 'Scarica';
  if (previewBtn) info.append(previewBtn);
  info.append(open, dl);
  if (!own && it.a && it.a !== 'CQ' && it.tipo >= 0 && !(NODO && it.a.toUpperCase() === NODO.toUpperCase())) {       // non per il nodo stesso
    const go = document.createElement('button'); go.type = 'button'; go.className = 'lnk'; go.textContent = 'Invia a ' + it.a;
    go.addEventListener('click', () => sdDeliver(it));
    info.appendChild(go);
  }
  if (!own) {
    const del = document.createElement('button'); del.type = 'button'; del.className = 'lnk'; del.textContent = 'Elimina';
    del.addEventListener('click', () => sdDrop(it));
    info.appendChild(del);
  }
  if (own) {
    const rm = document.createElement('button'); rm.type = 'button'; rm.className = 'lnk'; rm.textContent = 'Togli dalla SD';
    rm.addEventListener('click', async () => {
      if (!confirm('Togliere ' + it.nome + ' dalla SD?')) return;
      try { const j = await (await fetch('/api/sd/togli?c=' + encodeURIComponent(it.nome), { method: 'POST' })).json(); sdSay(j.ok ? it.nome + ' tolto.' : (j.msg || 'Non riuscito.'), j.ok ? 'ok' : 'err'); } catch (e) { sdSay('Il nodo non risponde: ' + e.message, 'err'); }
      sdLoad();
    });
    info.appendChild(rm);
  }
  card.append(th, info); return card;
}
// Invio a mano alla destinataria (prova N -> B): lo stesso che il nodo fa da solo. Prima le manda l'avviso in voce a R5 (come una mobile con il nodo); se non risponde, lo stesso a R10 (se e' gia' in modo Dati).
// Con il SI il nodo passa ai dati e comincia la negoziazione. Dopo il SI, se l'HELLO non ha risposta in 90 s lascia perdere.
// Elimina un oggetto arrivato dalla radio (le foto mandate per prova): il lavoro lo fa il nodo nel suo ciclo, la pagina chiede l'esito e poi rilegge l'elenco.
async function sdDrop(it) {
  if (!confirm('Eliminare l\'oggetto #' + it.id + (it.da ? ' di ' + it.da : '') + ' (' + fmtB(it.dim) + ') dalla SD? Non si recupera.')) return;
  try {
    const j = await (await fetch('/api/sd/elimina?o=' + it.id, { method: 'POST' })).json();
    if (!j.ok) { sdSay(j.msg || 'Non riuscito.', 'err'); return; }
    sdSay('Elimino #' + it.id + '…', 'wait');
    for (let i = 0; i < 12; i++) {
      await new Promise(r => setTimeout(r, 500));
      const e = await (await fetch('/api/sd/elimina', { cache: 'no-store' })).json();
      if (!e.attesa) { sdSay(e.esito === 2 ? 'Non si puo\': il nodo sta usando quell\'oggetto adesso. Riprova fra poco.' : '#' + it.id + ' eliminato.', e.esito === 2 ? 'err' : 'ok'); sdLoad(); return; }
    }
    sdSay('Il nodo e\' occupato: riprova fra poco.', 'err');
  } catch (e) { sdSay('Il nodo non risponde: ' + e.message, 'err'); }
}
let sdDelTimer = null, NODO = '';
async function sdDeliver(it) {
  if (!confirm('Il nodo prova a mandare l\'oggetto #' + it.id + ' a ' + it.a + '.\n\n1) Avviso in voce a R5: la mobile di ' + it.a + ' (in voce) mostra la richiesta e risponde SI con il PTT o dall\'app.\n2) Se non risponde, lo stesso avviso a R10 (mobile gia\' in modo Dati).\n3) Con il SI il nodo passa ai dati e manda l\'immagine.\n\nPuo\' durare un paio di minuti; durante l\'avviso a R10 e l\'invio il nodo non ripete la voce. Procedo?')) return;
  try {
    const j = await (await fetch('/api/sd/consegna?o=' + it.id, { method: 'POST' })).json();
    if (!j.ok) { sdSay(j.msg || 'Non riuscito.', 'err'); return; }
    sdSay(j.msg, 'wait'); clearInterval(sdDelTimer);
    sdDelTimer = setInterval(sdDelPoll, 1500);
  } catch (e) { sdSay('Il nodo non risponde: ' + e.message, 'err'); }
}
async function sdDelPoll() {
  try {
    const j = await (await fetch('/api/sd/consegna', { cache: 'no-store' })).json();
    const FASE = { R5: 'Avviso in voce (R5) a ' + j.a + ': aspetto il suo SI (circa 30 s)…', R10: 'Nessuna risposta a R5: avviso a R10 (dati) a ' + j.a + ' (fino a 45 s)…', invio: j.a + ' ha detto SI: il nodo passa ai dati e manda l\'immagine…' };
    const T = { attesa: ['Richiesta in coda…', 'wait'], inCorso: [FASE[j.fase] || 'In corso…', 'wait'], consegnato: ['Consegnato a ' + j.a + '.', 'ok'], nessunaRisposta: [j.fase === 'invio' ? j.a + ' ha detto SI ma non ha risposto all\'HELLO a R10 entro 90 s: il nodo è tornato alla voce.' : j.a + ' non ha risposto né a R5 né a R10: il nodo è tornato alla voce.', 'err'], rifiutata: [j.a + ' ha risposto NO.', 'err'], fallita: ['Invio a ' + j.a + ' non riuscito (il collegamento è caduto).', 'err'], errore: [j.msg || 'Non riuscito.', 'err'] };
    const t = T[j.stato]; if (!t) { clearInterval(sdDelTimer); return; }
    sdSay(t[0], t[1]);
    if (!['attesa', 'inCorso'].includes(j.stato)) { clearInterval(sdDelTimer); sdLoad(); }
  } catch (e) { /* il nodo e' occupato: si riprova */ }
}
async function sdLoad() {
  try {
    const j = await (await fetch('/api/sd/elenco', { cache: 'no-store' })).json();
    sdGen++; sdQ.length = 0;
    $('sdobj').textContent = ''; $('sdup').textContent = '';
    if (!j.sd) { $('sdst').textContent = 'SD non pronta (non c\'è o non si legge).'; return; }
    NODO = j.nodo || '';
    $('sdst').textContent = 'Oggetti elencati: ' + (j.oggetti.length + j.caricati.length) + ', ' + fmtB(j.usati) + ' in tutto (SD da ' + fmtB(j.totale) + ')' + (j.troncato ? ' · elenco troncato (troppe voci)' : '') + '.';
    const obj = j.oggetti.slice().sort((a, b) => b.id - a.id);
    if (!obj.length) { const p = document.createElement('p'); p.className = 'hint'; p.textContent = 'Nessun oggetto arrivato dalla radio.'; $('sdobj').appendChild(p); }
    for (const it of obj) $('sdobj').appendChild(sdCard(it, false));
    if (!j.caricati.length) { const p = document.createElement('p'); p.className = 'hint'; p.textContent = 'Nessun file caricato da questa pagina.'; $('sdup').appendChild(p); }
    for (const it of j.caricati.slice().sort((a, b) => a.nome.localeCompare(b.nome))) $('sdup').appendChild(sdCard(it, true));
  } catch (e) { $('sdst').textContent = 'Il nodo non risponde: ' + e.message; }
}
async function sdFit(file, maxKB) {                           // stesso metodo del telefono (site/telefono.html, comprimi): lato 320...32, qualita' 0,85...0,15, il primo JPEG che sta nel limite
  if (!/^image\//.test(file.type)) return file;
  const target = maxKB * 1000;
  if (file.type === 'image/jpeg' && file.size <= target) return file;     // gia' abbastanza piccola: non si tocca
  let bmp; try { bmp = await createImageBitmap(file); } catch (e) { return file; }
  const cv = document.createElement('canvas'), cx = cv.getContext('2d');
  for (const lato of [320, 256, 192, 160, 128, 96, 64, 48, 32]) {
    const k = Math.min(1, lato / Math.max(bmp.width, bmp.height)), w = Math.max(1, Math.round(bmp.width * k)), h = Math.max(1, Math.round(bmp.height * k));
    cv.width = w; cv.height = h; cx.drawImage(bmp, 0, 0, w, h);
    for (const q of [0.85, 0.75, 0.65, 0.55, 0.45, 0.35, 0.25, 0.15]) {
      const blob = await new Promise(r => cv.toBlob(r, 'image/jpeg', q));
      if (blob && blob.size <= target) return new File([blob], file.name.replace(/\.[^.]*$/, '') + '.jpg', { type: 'image/jpeg' });
    }
  }
  return file;                                                 // neanche a 32 punti ci sta: si carica l'originale
}
try { $('sdresize').checked = localStorage.getItem('vl_sdresize') === '1'; const m = localStorage.getItem('vl_sdmax'); if (m && +m >= 2 && +m <= 64) $('sdmax').value = m; } catch (e) { /* senza memoria: valori di base */ }
const sdSaveOpt = () => { try { localStorage.setItem('vl_sdresize', $('sdresize').checked ? '1' : '0'); localStorage.setItem('vl_sdmax', $('sdmax').value); } catch (e) { /* solo per questa sessione */ } };
$('sdresize').addEventListener('change', sdSaveOpt); $('sdmax').addEventListener('change', sdSaveOpt);
async function sdUpload(files) {
  files = Array.from(files); if (!files.length) return;
  let ok = 0, bad = [], resized = [];
  for (let i = 0; i < files.length; i++) {
    let f = files[i];
    if ($('sdresize').checked) { const mx = Math.max(2, Math.min(64, +$('sdmax').value || 10)); sdSay('Ridimensiono ' + f.name + '…'); const before = f.size, orig = f.name; f = await sdFit(f, mx); if (f.size < before) resized.push(orig + ' ' + fmtB(before) + ' → ' + fmtB(f.size)); }
    if (f.size > SD_MAX) { bad.push(f.name + ' (oltre ' + fmtB(SD_MAX) + ')'); continue; }
    sdSay('Carico ' + (i + 1) + ' di ' + files.length + ': ' + f.name + '…');
    try {
      const fd = new FormData(); fd.append('file', f, f.name);
      const j = await (await fetch('/api/sd/carica', { method: 'POST', body: fd })).json();
      if (j.ok) ok++; else bad.push(f.name + (j.msg ? ' (' + j.msg + ')' : ''));
    } catch (e) { bad.push(f.name + ' (il nodo non risponde)'); }
  }
  sdSay((ok ? ok + ' file sulla SD. ' : '') + (resized.length ? 'Ridimensionate: ' + resized.join(', ') + '. ' : '') + (bad.length ? 'Non caricati: ' + bad.join(', ') + '.' : ''), bad.length ? 'err' : 'ok');
  sdLoad();
}
const dz = $('drop');
dz.addEventListener('dragover', ev => { ev.preventDefault(); dz.classList.add('over'); });
dz.addEventListener('dragleave', () => dz.classList.remove('over'));
dz.addEventListener('drop', ev => { ev.preventDefault(); dz.classList.remove('over'); if (ev.dataTransfer && ev.dataTransfer.files.length) sdUpload(ev.dataTransfer.files); });
window.addEventListener('dragover', ev => { if (ev.dataTransfer && Array.from(ev.dataTransfer.types || []).includes('Files')) ev.preventDefault(); });
window.addEventListener('drop', ev => { if (ev.dataTransfer && Array.from(ev.dataTransfer.types || []).includes('Files') && !dz.contains(ev.target)) ev.preventDefault(); });   // un file lasciato fuori dalla zona non fa aprire il file nel browser
$('sdpick').addEventListener('click', () => $('sdfile').click());
$('sdfile').addEventListener('change', () => { sdUpload($('sdfile').files); $('sdfile').value = ''; });
$('sdrefresh').addEventListener('click', sdLoad);
</script></body></html>)HTML";
