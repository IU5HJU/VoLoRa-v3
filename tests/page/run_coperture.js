// Prova del menu «Coperture» della pagina pubblica /mappa del reflector (reflector/mappa_pubblica.html) con /copertura/... finto: il pulsante compare solo se le coperture sono attive, i tre layer
// (misurata R10, misurata R5, prevista) si accendono e spengono, il periodo viene dallo storico, il clic su un nodo apre la sua copertura, la scelta si ricorda. Mai su un reflector vero con dati veri.
//   node tests/page/run_coperture.js
const { chromium } = require('playwright');
const http = require('http'), fs = require('fs'), path = require('path');
const root = path.resolve(__dirname, '../..');
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };
const status = { reflector: { name: 'prova', mode: 'standard', uptimeS: 5 }, talking: null, clients: [{ call: 'IU5HJU', lat: 43.9, lon: 10.9, rx: false, tx: false, v3: true }, { call: 'IK5XYZ', lat: 44.2, lon: 11.2, rx: false, tx: false }], routes: [], recent: [], messages: [] };
const zeros = () => Array(36).fill(0);
const arr = (m) => { const a = zeros(); Object.keys(m).forEach(k => { a[+k] = m[k]; }); return a; };
const cur = { ok: true, nodo: 'IU5HJU/N', periodo: 'corrente', riassunto: false, settori: 36, lat: 43.9, lon: 10.9, n: 3.0, k: 3.29, r0: 4.5, da: 1, a: 2, punti10: 5, punti5: 2,
  r10: arr({ 9: 4.5, 20: 7.0, 21: 6.0 }), r5: arr({ 1: 1.2 }), p10: arr({}).map((v, i) => ({ 9: 4.5, 20: 7.0, 21: 6.0 })[i] || 4.5), p5: Array(36).fill(1.37) };
const nodi = { ok: true, spazio: { usatoKB: 100, tettoKB: 40960, pieno: false, scartati: 0 }, nodi: [{ nodo: 'IU5HJU/N', dir: 'IU5HJU-N', lat: 43.9, lon: 10.9, mesi: ['2026-11', '2026-12'], riassunti: ['2026-04', '2026-11'] },
  { nodo: 'IK5XYZ/N<img src=x onerror=alert(1)>', dir: 'IK5XYZ-N', lat: 44.2, lon: 11.2, mesi: ['2026-12'], riassunti: [] }] };
(async () => {
  let attive = true; const richieste = [];
  const srv = http.createServer((req, res) => {
    const u = req.url.split('?')[0]; richieste.push(u);
    const f = { '/mappa/leaflet.js': ['site/vendor/leaflet/leaflet.js', 'text/javascript'], '/mappa/leaflet.css': ['site/vendor/leaflet/leaflet.css', 'text/css'] }[u];
    if (u === '/mappa') { const t = fs.readFileSync(path.join(root, 'site/mappa-tracce.js'), 'utf8'); res.writeHead(200, { 'Content-Type': 'text/html' }); res.end(fs.readFileSync(path.join(root, 'reflector/mappa_pubblica.html'), 'utf8').replace('<!--TRACCE-->', '<script>' + t + '</script>')); return; }
    if (u === '/status.json') { res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(status)); return; }
    if (u.startsWith('/copertura/')) {
      if (!attive) { res.writeHead(404, { 'Content-Type': 'application/json' }); res.end('{"ok":false,"error":"coperture non attive"}'); return; }
      const ok = b => { res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(b)); };
      if (u === '/copertura/nodi.json') { ok(nodi); return; }
      if (u === '/copertura/IU5HJU-N/corrente.json') { ok(cur); return; }
      if (u === '/copertura/IU5HJU-N/2026-04.json') { ok(Object.assign({}, cur, { periodo: '2026-04', riassunto: true, punti10: 1, punti5: 0, r10: arr({ 4: 3.0 }), r5: zeros() })); return; }
      res.writeHead(404, { 'Content-Type': 'application/json' }); res.end('{"ok":false,"error":"non trovato"}'); return;
    }
    if (!f) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': f[1] }); fs.createReadStream(path.join(root, f[0])).pipe(res);
  }).listen(0);
  const port = srv.address().port;
  const browser = await chromium.launch(process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {});
  const mk = async () => { const p = await browser.newPage({ viewport: { width: 390, height: 800 } }); p.errors = []; p.dialog = false; p.on('pageerror', e => p.errors.push(String(e))); p.on('dialog', d => { p.dialog = true; d.dismiss(); }); await p.route('https://tile.openstreetmap.org/**', r => r.abort()); return p; };
  // 1) coperture non attive: il pulsante resta nascosto e la mappa funziona come prima
  attive = false;
  let page = await mk();
  await page.goto(`http://127.0.0.1:${port}/mappa`); await page.waitForSelector('#map .mk', { timeout: 5000 }); await page.waitForTimeout(500);
  check(!(await page.isVisible('#covbtn')), 'coperture spente sul reflector: il pulsante non si vede');
  check(await page.locator('#map .mk').count() === 2, 'e la mappa mostra i nodi come prima');
  await page.close();
  // 2) coperture attive
  attive = true;
  page = await mk();
  await page.goto(`http://127.0.0.1:${port}/mappa`); await page.waitForSelector('#map .mk', { timeout: 5000 });
  check(await page.waitForSelector('#covbtn:not([hidden])', { timeout: 5000 }).then(() => true, () => false), 'coperture attive: compare il pulsante Coperture');
  check(!(await page.isVisible('#covpanel')) && await page.locator('#map path[stroke="#1f7ae0"]').count() === 0, 'a pannello chiuso non si disegna niente');
  await page.click('#covbtn');
  check(await page.isVisible('#covpanel') && (await page.getAttribute('#covbtn', 'aria-expanded')) === 'true', 'il pulsante apre il pannello');
  check((await page.locator('#covnodo option').allTextContents()).join('|') === 'Tutti i nodi|IU5HJU/N|IK5XYZ/N<img src=x onerror=alert(1)>', 'elenco dei nodi (il nome strano e\' solo testo)');
  check(await page.waitForFunction(() => document.querySelectorAll('#map path[stroke="#1f7ae0"]').length === 3, null, { timeout: 4000 }).then(() => true, () => false), 'misurata R10: tre spicchi (3 settori con dati)');
  check(await page.locator('#map path[stroke="#e8590c"]').count() === 1, 'misurata R5: uno spicchio');
  check(await page.locator('#map path[stroke="#7a3fd0"]').count() === 2, 'prevista: il cerchio deformato e il R5 previsto tratteggiato');
  check((await page.textContent('#covinfo')).includes('R10 5 punti') && (await page.textContent('#covinfo')).includes('cerchio di partenza 4,5 km') && (await page.textContent('#covinfo')).includes('non e\' una misura'), 'riga di numeri e avviso «previsione»');
  check(await page.evaluate(() => { const [la, lo] = covDest(43.9, 10.9, 4.5, 90); return Math.abs(distKm(43.9, 10.9, la, lo) - 4.5) < 0.02 && Math.abs(la - 43.9) < 0.01 && lo > 10.9; function distKm(a, b, c, d) { const r = Math.PI / 180, x = Math.sin((c - a) * r / 2) ** 2 + Math.cos(a * r) * Math.cos(c * r) * Math.sin((d - b) * r / 2) ** 2; return 12742 * Math.asin(Math.sqrt(x)); } }), 'geometria: 4,5 km verso est');
  await page.uncheck('#cov10');
  check(await page.waitForFunction(() => document.querySelectorAll('#map path[stroke="#1f7ae0"]').length === 0 && document.querySelectorAll('#map path[stroke="#e8590c"]').length === 1, null, { timeout: 3000 }).then(() => true, () => false), 'spenta la misurata R10: sparisce lei, restano gli altri layer');
  await page.uncheck('#covv');
  check(await page.waitForFunction(() => document.querySelectorAll('#map path[stroke="#7a3fd0"]').length === 0, null, { timeout: 3000 }).then(() => true, () => false), 'spenta la prevista');
  check(await page.evaluate(() => { const v = JSON.parse(localStorage.getItem('vl.mappa.cop')); return v.r10 === false && v.prev === false && v.r5 === true; }), 'la scelta dei layer si ricorda');
  await page.check('#cov10'); await page.check('#covv');
  // periodo
  await page.selectOption('#covnodo', 'IU5HJU-N');
  check((await page.locator('#covper option').allTextContents()).join('|') === 'Corrente (ultimi 30 giorni)|2026-12 (storico)|2026-11 (storico)|2026-04 (riassunto)', 'periodo: corrente, i mesi dallo storico e quelli di cui resta il riassunto');
  check(!(await page.isVisible('#covdl')), 'periodo corrente: niente scarico');
  await page.selectOption('#covper', '2026-12');
  check(await page.isVisible('#covdl') && (await page.getAttribute('#covdl', 'href')) === '/copertura/IU5HJU-N/2026-12.jsonl', 'un mese con il file: il link per scaricarlo');
  await page.selectOption('#covper', '2026-04');
  check(await page.waitForFunction(() => document.querySelectorAll('#map path[stroke="#1f7ae0"]').length === 1, null, { timeout: 3000 }).then(() => true, () => false) && !(await page.isVisible('#covdl')) && (await page.textContent('#covinfo')).includes('solo riassunto'), 'un mese solo riassunto: disegnato dal riassunto, senza scarico, e lo dice');
  await page.selectOption('#covper', '2026-11');
  await page.waitForTimeout(500);
  check((await page.textContent('#covinfo')).includes('nessun dato'), 'un periodo senza dati: lo dice');
  check(richieste.some(u => u === '/copertura/IU5HJU-N/2026-04.json'), 'la mappa chiede al reflector il periodo scelto');
  check(!(await page.textContent('#covinfo')).includes('Storico pieno'), 'spazio non esaurito: nessun avviso');
  nodi.spazio.pieno = true; await page.evaluate(() => covNodes()); await page.selectOption('#covper', 'corrente'); await page.waitForTimeout(600);
  check((await page.textContent('#covinfo')).includes('Storico pieno'), 'tetto di spazio raggiunto: la mappa lo dice');
  nodi.spazio.pieno = false;
  // clic su un nodo
  await page.selectOption('#covper', 'corrente'); await page.selectOption('#covnodo', '');
  await page.evaluate(() => { document.getElementById('covchiudi').click(); });
  check(!(await page.isVisible('#covpanel')) && await page.locator('#map path[stroke="#1f7ae0"]').count() === 0, 'Chiudi: il pannello si chiude e i layer spariscono');
  await page.locator('#map .mk', { hasText: 'IU5HJU/N' }).click();
  check(await page.isVisible('#covpanel') && (await page.inputValue('#covnodo')) === 'IU5HJU-N', 'clic sul nodo: si apre la sua copertura');
  check(await page.waitForFunction(() => document.querySelectorAll('#map path[stroke="#1f7ae0"]').length === 3, null, { timeout: 4000 }).then(() => true, () => false), 'e i suoi spicchi compaiono');
  check(!page.dialog && page.errors.length === 0, 'nessun errore e nessun codice eseguito dai nomi: ' + page.errors.join(' | '));
  // la scelta si ricorda al ricaricamento
  await page.reload(); await page.waitForSelector('#covbtn:not([hidden])', { timeout: 5000 });
  await page.click('#covbtn');
  check((await page.inputValue('#covnodo')) === 'IU5HJU-N', 'dopo il ricaricamento il nodo scelto resta');
  await browser.close(); srv.close();
  console.log(fails ? fails + ' prove fallite' : 'menu Coperture: tutte le prove passate');
  process.exit(fails ? 1 : 0);
})().catch(e => { console.error(e); process.exit(1); });
