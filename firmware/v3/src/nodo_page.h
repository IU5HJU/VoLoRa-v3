// GENERATO da tools/gen_nodo_page.py da firmware/v3/web/nodo.html: non modificare a mano.
// La pagina di configurazione del nodo sulla rete di casa (nodo_web.h, main_nodo.cpp).
#pragma once

static const char kNodoPage[] = R"HTML(<!doctype html>
<html lang="it"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>VoLoRa V3: il nodo</title>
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
</style></head><body>
<h1>VoLoRa V3: il nodo</h1>
<p id="stato">Leggo le impostazioni…</p>
<form id="f" autocomplete="off">
<label for="call">Nominativo del nodo (il /N si aggiunge da solo)</label><input id="call" maxlength="12" spellcheck="false" placeholder="N0CALL">
<label for="loc">Locatore del nodo (6 caratteri: la sua posizione, sempre trasmessa)</label><input id="loc" maxlength="6" spellcheck="false" placeholder="AA00aa">
<h2>Radio</h2>
<label for="freq">Frequenza di lavoro (MHz)</label><input id="freq" inputmode="decimal" maxlength="10" spellcheck="false" placeholder="433.475">
<p class="hint">Impostala uguale su tutte le schede della rete. Si controlla solo il campo di sintonia del chip.</p>
<label for="pow">Potenza (dBm)</label><select id="pow"></select>
<h2>Wi-Fi</h2>
<label for="wssid">Nome della rete (senza spazi)</label><input id="wssid" maxlength="39" spellcheck="false">
<label for="wpass">Password (vuota = lascia quella salvata)</label><input id="wpass" type="text" maxlength="69" autocomplete="off" data-lpignore="true" data-1p-ignore spellcheck="false">
<h2>Reflector</h2>
<label for="rhost">Indirizzo del reflector</label><input id="rhost" maxlength="47" spellcheck="false" placeholder="reflector.example.org">
<label for="rport">Porta</label><input id="rport" type="number" min="1" max="65535" value="5400">
<label for="rid">Id del nodo (scelto nel file dei client del reflector)</label><input id="rid" type="number" min="1">
<label for="rkey">Chiave (32 cifre esadecimali; vuota = lascia quella salvata)</label><input id="rkey" type="text" maxlength="32" autocomplete="off" data-lpignore="true" data-1p-ignore spellcheck="false">
<h2>Chiave del sysop</h2>
<label for="skey">Chiave del sysop del nodo (32 cifre esadecimali; vuota = lascia quella salvata)</label><input id="skey" maxlength="32" autocomplete="off" spellcheck="false">
<p class="hint">Firma i comandi del sysop e i <strong>firmware dell'aggiornamento</strong>: senza chiave il nodo non accetta nessun aggiornamento. Una chiave per nodo; non si rilegge mai dal nodo.</p>
<h2>Il nodo su APRS e identificazione</h2>
<label for="ntext">Testo del nodo su APRS (facoltativo, fino a 40 caratteri)</label><input id="ntext" maxlength="40" spellcheck="false" placeholder="Nodo VoLoRa V3">
<p class="hint">Lo legge chi guarda la mappa APRS. Vuoto = il testo di base.</p>
<label for="idint">Identificazione ogni (minuti, 1-10)</label><input id="idint" type="number" min="1" max="10" value="10">
<p class="hint">Ogni quanti minuti di attività il ripetitore dice il suo nominativo. Si applica al riavvio.</p>
<button type="button" id="idnow">Trasmetti l'identificativo adesso</button>
<p class="hint" id="idnowmsg">Per provare il nodo: dice il nominativo con il <code>/N</code> e la frequenza, solo se il canale è libero. Non cambia nessuna impostazione.</p>
<h2>Riposo e sveglia</h2>
<label><input id="riposo" type="checkbox" checked>Nodo a riposo a R10: la voce lo sveglia</label>
<p class="hint">A riposo il nodo ascolta a R10 (incontro e dati). La mobile in <strong>voce standard</strong> lo sveglia con un HELLO R10 al primo PTT dopo un silenzio; il nodo passa a R5 e ripete la voce. Spenta, il nodo sta sempre in voce a R5 (come prima). Vale dal riavvio; serve il nominativo del nodo (con il nominativo il nodo ascolta la voce standard V3, anche con la spunta «Ripetitore isofrequenza» spenta).</p>
<label for="tenuta">Tenuta: secondi di veglia dopo l'ultimo pacchetto di voce (10-120)</label><input id="tenuta" type="number" min="10" max="120" value="40">
<p class="hint">Scaduta la tenuta il nodo manda un BEACON a R5 («torno a R10: al prossimo PTT serve la sveglia») e torna a R10.</p>
<h2>L'ora per le mobili</h2>
<label><input id="ora10" type="checkbox" checked>BEACON con l'ora anche a R10 (per le mobili in voce diretta a riposo)</label>
<p class="hint">Il nodo prende l'ora da NTP e la manda alle mobili con un BEACON ogni 10 minuti a R5 (voce standard). Con questa spunta ne manda anche uno a <strong>R10</strong>, per le mobili ferme in voce diretta che ascoltano a R10. Il beacon a R10 esce in una <strong>finestra riservata ai nodi</strong> (gli ultimi 2 s del ciclo da 10 s, che le mobili non usano), scelta dal nominativo: una mobile con lo stesso nominativo base non si sovrappone mai. A R10 il frame dura circa 1,3 s e in quel tempo il nodo non sente la voce a R5. Serve il Wi-Fi (NTP).</p>
<label for="ora10n">Salta il beacon a R10 se nel periodo ci sono almeno questi turni di voce (0 = non saltare mai)</label><input id="ora10n" type="number" min="0" max="50" value="3">
<p class="hint"><strong>Regola automatica.</strong> Un nodo in altura con molto traffico ha già le mobili sincronizzate dal beacon a R5, che sentono di continuo, e il beacon a R10 toglie alla voce circa 1,3 s di sordità. Se nei 10 minuti precedenti il nodo ha sentito o trasmesso almeno questo numero di turni di voce (di base 3), il beacon a R10 di quel periodo <strong>si salta</strong>. Con poco traffico (un nodo di casa) esce sempre. Vale solo con la spunta qui sopra accesa: la spunta è l'interruttore generale.</p>
<h2>Ripetitore</h2>
<label><input id="rep" type="checkbox">Ripetitore isofrequenza (in più): il nodo ripete in aria la voce che sente in aria</label>
<strong>Che cosa fa il ripetitore</strong>
<ul class="hint" style="margin:.3em 0 0 1.2em;padding:0">
<li><strong>Anche con la spunta spenta</strong> il nodo ascolta sempre la voce V3, la manda in Internet (reflector) e trasmette in radio quello che arriva da Internet. La spunta aggiunge solo la ripetizione radio → radio.</li>
<li>Il nodo è un <strong>ripetitore isofrequenza</strong>: riceve e ritrasmette sulla <strong>stessa frequenza</strong>. Non usa due frequenze come i ripetitori FM.</li>
<li>Lavora a <strong>turni molto veloci</strong>: prima ascolta (RX), poi trasmette (TX), poi torna ad ascoltare. Non fa le due cose insieme.</li>
<li>Una scheda mobile parla in <strong>Voce standard</strong> vicino al nodo. Il nodo ripete la sua voce subito dopo, con un ritardo di una frazione di secondo.</li>
<li>Così la sentono anche le mobili che non la sentirebbero direttamente: <strong>più portata</strong>, come con un ripetitore su un colle.</li>
<li>Con il <strong>reflector</strong> collegato, il nodo porta la stessa voce anche in rete.</li>
<li>Ogni tanto il nodo dice il suo nominativo, con il <code>/N</code> in fondo.</li>
<li>Due nodi che si sentono fra loro vanno messi su <strong>frequenze diverse</strong>.</li>
<li>Per accenderlo servono il nominativo e il locatore del nodo.</li>
</ul>
<label for="nssid">SSID APRS (1-15) con cui il reflector pubblica il nodo</label><input id="nssid" type="number" min="1" max="15" value="11">
<button type="submit" id="save">Salva e riavvia il nodo</button>
<p class="hint">Si salva tutto insieme e il nodo si riavvia una sola volta (se qualcosa è cambiato). Le impostazioni restano nella scheda anche dopo un aggiornamento del firmware.</p>
</form>
<h2>Archivio sulla SD</h2>
<div id="sd">
<p class="hint" id="sdst">Leggo la SD…</p>
<div id="drop" tabindex="0">Trascina qui i file da mettere sulla SD<br><span class="hint">oppure <button type="button" class="sec" id="sdpick" style="width:auto;display:inline;margin:0;padding:.2rem .6rem">scegli dal computer</button></span></div>
<input id="sdfile" type="file" multiple hidden>
<label style="font-weight:400"><input type="checkbox" id="sdresize"> ridimensiona le foto prima di caricarle, al massimo <input id="sdmax" type="number" min="2" max="64" value="10" style="width:4.5rem;display:inline"> kB</label>
<p class="hint">Come nel telefono: la foto si rimpicciolisce (lato fino a 320 punti) e si ricomprime in JPEG finché sta nei kB scelti. Si risparmia spazio sulla SD e tempo di caricamento; un file che non è una foto resta com'è.</p>
<p id="sdmsg" class="hint"></p>
<h3>Arrivati dalla radio</h3>
<div id="sdobj"></div>
<h3>Caricati da qui</h3>
<div id="sdup"></div>
<button type="button" class="sec" id="sdrefresh">Aggiorna l'elenco</button>
<p class="hint">Foto, testi e file arrivati dalla radio stanno nell'archivio del nodo (non si cancellano da qui). I file trascinati sulla pagina restano sulla SD in una cartella a parte: non vanno in radio. Per scaricare si può anche <strong>trascinare una voce fuori dalla pagina</strong> (Chrome). Il tipo si riconosce dal contenuto; HTML e SVG non vengono mai mostrati.</p>
</div>
<h2>Aggiornamento del firmware</h2>
<div id="ota">
<p class="hint" id="otast">Leggo lo stato…</p>
<label for="otaurl">Indirizzo del firmware (la cartella dove stanno <code>build.json</code> e <code>nodo.vl3f</code>)</label><input id="otaurl" type="text" maxlength="150" autocomplete="off" spellcheck="false">
<p class="hint">Di base è la pagina del progetto su GitHub. <strong>Il firmware lo scarica questo browser</strong> (il computer deve avere Internet) e lo passa al nodo a pezzi: il nodo non ha la memoria per una connessione HTTPS. Il nodo controlla scheda, ruolo, versione più nuova, lunghezza, CRC e SHA-256, e che lo SHA-256 sia quello di <code>build.json</code>.</p>
<button type="button" class="sec" id="otasave">Salva l'indirizzo</button> <button type="button" id="otasearch">Cerca aggiornamento</button> <button type="button" id="otago">Scarica e installa</button> <button type="button" id="otaclear">Annulla</button>
<div style="height:8px;background:#ccc;margin:.6em 0"><div id="otabar" style="height:8px;width:0;background:#2a7"></div></div>
<p id="otamsg" class="hint"></p>
<p class="hint">Il firmware nuovo parte <strong>in prova</strong>: se non si conferma (radio viva e 3 minuti di funzionamento sano) il nodo <strong>torna da solo alla versione di prima</strong>. Il nodo non installa con una voce in corso. Aggiorna <strong>un nodo per volta</strong>, per non lasciare la rete senza ripetitori.</p>
</div>
<p id="st" hidden></p>
<script>
'use strict';
const $ = id => document.getElementById(id);
const say = (t, c) => { const e = $('st'); e.hidden = !t; e.textContent = t; e.className = c || ''; };
let first = true, cur = null;
async function load() {
  const r = await fetch('/api/cfg', { cache: 'no-store' }); if (!r.ok) throw new Error('HTTP ' + r.status);
  const c = cur = await r.json();
  const set = (id, v) => { if (first || document.activeElement !== $(id)) $(id).value = v; };
  set('freq', c.freq ? Number(c.freq).toFixed(3) : '');
  const sel = $('pow'), POT = [17, 14, 10, 7, 5, 2, 0, -3, -6, -9].filter(v => v >= c.pmin && v <= c.pmax);
  if (sel.options.length !== POT.length) { sel.innerHTML = ''; for (const v of POT) { const o = document.createElement('option'); o.value = v; o.textContent = v + ' dBm'; sel.appendChild(o); } }
  if (first || document.activeElement !== sel) sel.value = String(c.power);
  set('ntext', c.ntext || ''); set('idint', c.idint || 10);
  set('call', (c.call || '').replace(/\/N$/i, '')); set('loc', c.loc || ''); set('wssid', c.wssid || ''); set('rhost', c.rhost || 'iu5hju.ddns.net'); set('rport', c.rport || 5400); set('rid', c.rid || ''); set('nssid', c.nssid || 11);
  if (first || document.activeElement !== $('rep')) $('rep').checked = !!c.rep;
  if (first || document.activeElement !== $('ora10')) $('ora10').checked = c.ora10 !== false;
  set('ora10n', c.ora10n === undefined ? 3 : c.ora10n);
  if (first || document.activeElement !== $('riposo')) $('riposo').checked = c.riposo !== false;
  set('tenuta', c.tenuta === undefined ? 40 : c.tenuta);
  $('wpass').placeholder = c.wpass ? 'salvata' : ''; $('rkey').placeholder = c.rkey ? 'salvata' : ''; $('skey').placeholder = c.skey ? 'salvata' : '';
  $('stato').textContent = 'Nodo ' + c.chip + ', firmware ' + c.fw + ' · ' + (c.call ? 'nominativo ' + c.call : 'NOMINATIVO NON IMPOSTATO (la radio non ascolta)') + ' · Wi-Fi ' + (c.wifi ? 'collegato (' + c.ip + ')' : 'non collegato') +
    ' · reflector ' + (c.rhost ? (c.link ? 'collegamento ATTIVO' + (c.v3 ? ' (V3)' : '') : 'collegamento giù') : 'non configurato') + ' · ripetitore ' + (c.rep ? 'acceso' : 'spento');
  first = false;
}
$('f').addEventListener('submit', async ev => {
  ev.preventDefault(); $('save').disabled = true; say('Salvo…', 'wait');
  const b = new URLSearchParams();
  for (const id of ['skey', 'ora10n', 'tenuta', 'ntext', 'idint', 'freq', 'pow', 'call', 'loc', 'wssid', 'wpass', 'rhost', 'rport', 'rid', 'rkey', 'nssid']) b.set(id, $(id).value);
  b.set('rep', $('rep').checked ? '1' : '0'); b.set('ora10', $('ora10').checked ? '1' : '0'); b.set('riposo', $('riposo').checked ? '1' : '0');
  try {
    const r = await fetch('/api/salva', { method: 'POST', body: b });
    const j = await r.json();
    if (!j.ok) { say(j.msg || 'Non riuscito.', 'err'); $('save').disabled = false; return; }
    if (!j.riavvio) { say(j.msg, 'ok'); $('save').disabled = false; await load(); return; }
    say('Salvato. Il nodo si riavvia…', 'wait'); $('wpass').value = ''; $('rkey').value = ''; $('skey').value = '';
    const t0 = Date.now(); await new Promise(r => setTimeout(r, 4000));
    for (;;) {
      try { await load(); say('Fatto: il nodo è ripartito con le nuove impostazioni.', 'ok'); break; } catch (e) { if (Date.now() - t0 > 90000) { say('Il nodo non risponde: aspetta un po’ e ricarica la pagina (se cambia rete Wi-Fi può avere un altro indirizzo).', 'err'); break; } await new Promise(r => setTimeout(r, 2000)); }
    }
  } catch (e) { say('Il nodo non risponde: ' + e.message, 'err'); }
  $('save').disabled = false;
});
$('idnow').addEventListener('click', async () => {
  $('idnow').disabled = true;
  try { const r = await fetch('/api/identifica', { method: 'POST' }); const j = await r.json(); $('idnowmsg').textContent = j.msg || (j.ok ? 'Fatto.' : 'Non riuscito.'); $('idnowmsg').className = j.ok ? 'hint ok' : 'hint err'; }
  catch (e) { $('idnowmsg').textContent = 'Il nodo non risponde: ' + e.message; $('idnowmsg').className = 'hint err'; }
  $('idnow').disabled = false;
});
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
  const th = document.createElement('div'); th.className = 'th';
  const info = document.createElement('div'); info.className = 'info';
  if (it.mime.startsWith('image/')) {
    th.textContent = '…';
    sdLater(async () => {
      try {
        const r = await fetch(url); if (!r.ok) throw new Error('HTTP ' + r.status);
        const b = await r.blob(), im = document.createElement('img'), u = URL.createObjectURL(b);
        im.alt = fname; im.onerror = () => { th.textContent = 'immagine non leggibile'; };
        im.onload = () => { th.textContent = ''; th.appendChild(im); };
        im.src = u;
      } catch (e) { th.textContent = 'non si carica (' + e.message + ')'; }
    });
  }
  else if (it.mime.startsWith('text/')) { th.textContent = 'testo'; }
  else th.textContent = it.ext.toUpperCase();
  const t = document.createElement('div');
  t.textContent = own ? it.nome : ('#' + it.id + (it.da ? ' da ' + it.da : '') + (it.a && it.a !== it.da ? ' per ' + it.a : '') + (KIND[it.tipo] ? ' · ' + KIND[it.tipo] : ''));
  const sz = document.createElement('div'); sz.className = 'hint'; sz.textContent = fmtB(it.dim) + ' · ' + it.mime.split(';')[0];
  info.append(t, sz);
  if (it.mime.startsWith('text/') && it.dim <= 65536) {
    const pre = document.createElement('pre'); pre.textContent = '…'; info.appendChild(pre);
    sdLater(async () => { try { const r = await fetch(url); if (!r.ok) throw new Error('HTTP ' + r.status); const x = await r.text(); pre.textContent = x.length > 400 ? x.slice(0, 400) + '…' : x; } catch (e) { pre.textContent = '(non leggibile: ' + e.message + ')'; } });
  }
  const open = document.createElement('a'); open.href = url; open.target = '_blank'; open.rel = 'noopener'; open.textContent = 'Apri';
  const dl = document.createElement('a'); dl.href = url + '&scarica=1'; dl.download = fname; dl.textContent = 'Scarica';
  info.append(open, dl);
  if (!own && it.a && it.a !== 'CQ' && it.tipo >= 0 && !(cur && cur.call && it.a.toUpperCase() === cur.call.toUpperCase())) {       // non per il nodo stesso
    const go = document.createElement('button'); go.type = 'button'; go.className = 'lnk'; go.textContent = 'Invia a ' + it.a;
    go.addEventListener('click', () => sdDeliver(it));
    info.appendChild(go);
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
let sdDelTimer = null;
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
    $('sdst').textContent = 'SD: ' + fmtB(j.usati) + ' usati su ' + fmtB(j.totale) + (j.troncato ? ' · elenco troncato (troppe voci)' : '') + '.';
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
sdLoad();
// ---- aggiornamento del firmware da indirizzo (docs/ota-nodo-v3.md §9): cerca, scarica e installa; il lavoro lo fa il nodo, la pagina guarda lo stato
async function otaStatus() { const r = await fetch('/api/ota'); return r.json(); }
const OTA_CHUNK = 4096;
let otaUrlSet = false;
function otaShow(s) {
  let t = 'Versione in funzione: ' + s.build + ' (' + s.tag + '). SD: ' + (s.sd ? 'si' : 'NO') + ', area OTA ' + (s.area ? 'pronta' : 'NON pronta') + '.';
  if (s.disponibile) t += ' Disponibile: ' + s.disponibile + (s.disponibile > s.build ? ' (più nuova)' : ' (già installata o più vecchia)') + '.';
  if (s.prova === 1) t += ' Firmware nuovo IN PROVA (versione ' + s.nuova + ', avvio ' + s.avvii + ' di 3): si conferma da solo dopo 3 minuti sani.';
  if (s.prova === 2) t += ' Tornato alla versione di prima: la ' + s.cattiva + ' non si è confermata.';
  $('otast').textContent = t;
  if (!otaUrlSet && s.url) { $('otaurl').value = s.url; otaUrlSet = true; }
  const busy = s.cerco || s.scarico || s.applico || s.verifica;
  $('otasearch').disabled = busy; $('otago').disabled = busy; $('otasave').disabled = busy;
  $('otabar').style.width = (s.scarico && s.pezzi ? Math.round(100 * s.ricevuti / s.pezzi) : 0) + '%';
  return s;
}
const otaSay = (t, cls) => { $('otamsg').textContent = t; $('otamsg').className = 'hint ' + (cls || ''); };
const otaPost = async (path, body) => (await fetch(path, { method: 'POST', headers: body ? { 'Content-Type': 'application/x-www-form-urlencoded' } : {}, body })).json();
async function otaWait(flag, text) {
  for (let i = 0; i < 1200; i++) {
    await new Promise(r => setTimeout(r, 700));
    const s = otaShow(await otaStatus());
    if (!s[flag]) return s;
    otaSay(text(s));
  }
  throw new Error('il nodo non finisce');
}
$('otasave').addEventListener('click', async () => {
  try { const j = await otaPost('/api/ota/indirizzo', 'url=' + encodeURIComponent($('otaurl').value.trim())); otaSay(j.msg, j.ok ? 'ok' : 'err'); otaShow(await otaStatus()); otaUrlSet = false; if (j.ok) otaShow(await otaStatus()); }
  catch (e) { otaSay('Il nodo non risponde: ' + e.message, 'err'); }
});
const otaBase = () => { let u = $('otaurl').value.trim(); if (u && !u.endsWith('/')) u += '/'; return u; };
async function otaInfo() {                                   // build.json dall'indirizzo, letto dal browser
  const base = otaBase(); if (!/^https?:\/\//.test(base)) throw new Error('indirizzo non valido: deve cominciare con https://');
  let r; try { r = await fetch(base + 'build.json', { cache: 'no-store' }); } catch (e) { throw new Error('il browser non riesce a leggere ' + base + 'build.json (Internet? indirizzo?)'); }
  if (!r.ok) throw new Error('build.json non trovato (' + r.status + ')');
  const j = await r.json(); if (!j.build || !/^[0-9a-f]{64}$/i.test(j.sha256 || '')) throw new Error('build.json non e\' valido'); return j;
}
$('otasearch').addEventListener('click', async () => {
  try {
    const sv = await otaPost('/api/ota/indirizzo', 'url=' + encodeURIComponent($('otaurl').value.trim())); if (!sv.ok) { otaSay(sv.msg, 'err'); return; }
    const st = await otaStatus(), j = await otaInfo();
    otaSay(j.build > st.build ? 'Disponibile la versione ' + j.build + ' (installata ' + st.build + ').' : 'Il nodo è aggiornato (versione ' + st.build + ').', j.build > st.build ? 'ok' : '');
  } catch (e) { otaSay(e.message, 'err'); }
});
$('otago').addEventListener('click', async () => {
  if (!confirm('Scaricare e installare il firmware? Il nodo si riavvia. Se non si conferma torna da solo alla versione di prima. Non farlo con una voce in corso.')) return;
  $('otasearch').disabled = $('otago').disabled = $('otasave').disabled = true;
  try {
    const sv = await otaPost('/api/ota/indirizzo', 'url=' + encodeURIComponent($('otaurl').value.trim())); if (!sv.ok) { otaSay(sv.msg, 'err'); return; }
    const st = await otaStatus(), inf = await otaInfo();
    if (inf.build <= st.build) { otaSay('Il nodo è aggiornato (versione ' + st.build + ').'); return; }
    otaSay('Scarico il firmware ' + inf.build + ' dal browser…');
    let r; try { r = await fetch(otaBase() + 'nodo.vl3f', { cache: 'no-store' }); } catch (e) { throw new Error('il browser non riesce a leggere nodo.vl3f'); }
    if (!r.ok) throw new Error('nodo.vl3f non trovato (' + r.status + ')');
    const buf = new Uint8Array(await r.arrayBuffer());
    if (buf.length < 96 || String.fromCharCode(buf[0], buf[1], buf[2], buf[3]) !== 'VL3F') throw new Error('il file scaricato non è un firmware VoLoRa');
    await otaPost('/api/ota/annulla');
    for (let off = 0; off < buf.length; off += OTA_CHUNK) {
      const j = await (await fetch('/api/ota/pezzo?off=' + off, { method: 'POST', body: buf.subarray(off, Math.min(buf.length, off + OTA_CHUNK)) })).json();
      if (!j.ok) { otaSay(j.msg || 'Pezzo rifiutato dal nodo.', 'err'); return; }
      $('otabar').style.width = Math.round(100 * Math.min(buf.length, off + OTA_CHUNK) / buf.length) + '%';
      otaSay('Passo il firmware al nodo… ' + Math.min(buf.length, off + OTA_CHUNK) + ' di ' + buf.length + ' byte');
    }
    otaSay('Il nodo verifica (CRC, SHA-256)…');
    const v = await otaPost('/api/ota/verifica?sha=' + inf.sha256.toLowerCase()); if (!v.ok) { otaSay(v.msg, 'err'); return; }
    const s2 = await otaWait('verifica', () => 'Il nodo verifica…');
    if (!s2.valida) { otaSay(s2.msg || 'Firmware non valido.', 'err'); return; }
    otaSay('Verificato (versione ' + s2.versione + '). Installo…');
    const a = await otaPost('/api/ota/applica'); if (!a.ok) { otaSay(a.msg, 'err'); return; }
    const t0 = Date.now();
    for (;;) {
      await new Promise(r => setTimeout(r, 1000));
      try { const s3 = otaShow(await otaStatus()); if (s3.applico) { otaSay('Installo… ' + s3.pct + '%'); continue; } if (s3.msg && !/Installazione in corso|Installato|Verifica/i.test(s3.msg)) { otaSay(s3.msg, 'err'); break; } if (/Installato/.test(s3.msg)) otaSay(s3.msg); }
      catch (e) { otaSay('Il nodo si sta riavviando nel firmware nuovo…'); await new Promise(r => setTimeout(r, 6000)); try { const s4 = otaShow(await otaStatus()); otaSay(s4.prova === 1 ? 'Il nodo è ripartito: firmware ' + s4.nuova + ' in prova.' : 'Il nodo è ripartito.', 'ok'); break; } catch (e2) { if (Date.now() - t0 > 120000) { otaSay('Il nodo non risponde: aspetta e ricarica la pagina.', 'err'); break; } } }
    }
  } catch (e) { otaSay(e.message || String(e), 'err'); }
  finally { try { otaShow(await otaStatus()); } catch (e) { /* il nodo non risponde */ } }
});
$('otaclear').addEventListener('click', async () => { const j = await otaPost('/api/ota/annulla'); otaSay(j.msg, j.ok ? 'ok' : 'err'); $('otabar').style.width = '0'; otaShow(await otaStatus()); });
otaStatus().then(otaShow).catch(() => {});
load().catch(e => { $('stato').textContent = 'Non riesco a leggere le impostazioni: ' + e.message; });
setInterval(() => { if (!$('save').disabled) load().catch(() => {}); }, 15000);
</script></body></html>)HTML";
