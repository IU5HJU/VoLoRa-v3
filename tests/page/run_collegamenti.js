// Prova della linea fra due mobili collegate in voce diretta sulla pagina pubblica /mappa (reflector/mappa_pubblica.html): `links` in /status.json + le due tracce = una linea tratteggiata
// fra le ultime posizioni e l'etichetta «A ↔ B voce diretta»; senza una delle due posizioni o senza `links` non si disegna niente. Mai su un reflector vero con dati veri.
//   node tests/page/run_collegamenti.js
const { chromium } = require('playwright');
const http = require('http'), fs = require('fs'), path = require('path');
const root = path.resolve(__dirname, '../..');
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };
let status;
(async () => {
  const srv = http.createServer((req, res) => {
    const u = req.url.split('?')[0];
    const f = { '/mappa/leaflet.js': ['site/vendor/leaflet/leaflet.js', 'text/javascript'], '/mappa/leaflet.css': ['site/vendor/leaflet/leaflet.css', 'text/css'] }[u];
    if (u === '/mappa') { const t = fs.readFileSync(path.join(root, 'site/mappa-tracce.js'), 'utf8'); res.writeHead(200, { 'Content-Type': 'text/html' }); res.end(fs.readFileSync(path.join(root, 'reflector/mappa_pubblica.html'), 'utf8').replace('<!--TRACCE-->', '<script>' + t + '</script>')); return; }
    if (u === '/status.json') { res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(status)); return; }
    if (!f) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': f[1] }); fs.createReadStream(path.join(root, f[0])).pipe(res);
  }).listen(0);
  const port = srv.address().port;
  const browser = await chromium.launch(process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {});
  const base = { reflector: { name: 'prova', mode: 'standard', uptimeS: 5 }, talking: null, clients: [{ call: 'IU5HJU/N', lat: 43.9, lon: 10.9, rx: false, tx: false, v3: true }], routes: [], recent: [], messages: [] };
  const tracks = { IZ5FSN: [[43.80, 10.88, 30]], IU5HJU: [[43.81, 10.89, 20]] };
  const run = async (st, fn) => {
    status = st; const page = await browser.newPage({ viewport: { width: 390, height: 800 } }); const errs = []; page.on('pageerror', e => errs.push(String(e)));
    await page.goto(`http://127.0.0.1:${port}/mappa`); await page.waitForSelector('#map .mk', { timeout: 5000 }); await page.waitForTimeout(600);
    await fn(page); check(errs.length === 0, 'nessun errore nella pagina' + (errs.length ? ': ' + errs.join(' | ') : '')); await page.close();
  };
  await run(Object.assign({}, base, { tracks, links: [{ a: 'IU5HJU', b: 'IZ5FSN', age: 130, rssi: -38 }] }), async page => {
    check(await page.locator('#map path[stroke="#1565C0"]').count() === 1, 'una linea fra le due stazioni');
    const t = await page.locator('#map .mk.lab').allTextContents();
    check(t.some(x => x.includes('IU5HJU') && x.includes('IZ5FSN') && x.includes('voce diretta') && x.includes('2 min fa')), 'etichetta con i due nominativi e l\'eta\'');
  });
  await run(Object.assign({}, base, { tracks: { IZ5FSN: tracks.IZ5FSN }, links: [{ a: 'IU5HJU', b: 'IZ5FSN', age: 5, rssi: -38 }] }), async page => {
    check(await page.locator('#map path[stroke="#1565C0"]').count() === 0, 'manca la posizione di una delle due: nessuna linea');
  });
  await run(Object.assign({}, base, { tracks }), async page => {
    check(await page.locator('#map path[stroke="#1565C0"]').count() === 0, 'senza links: nessuna linea (reflector senza la patch)');
  });
  await run(Object.assign({}, base, { tracks, links: [{ a: '<img src=x onerror=alert(1)>', b: 'IZ5FSN', age: 1, rssi: 0 }] }), async page => {
    check(await page.locator('#map path[stroke="#1565C0"]').count() === 0 && await page.locator('#map img[src="x"]').count() === 0, 'nominativo strano: niente linea e nessun codice eseguito');
  });
  // tempo trascorso leggibile (21/12/2026): ore, minuti, secondi; con ?debug anche i secondi come prima
  await run(Object.assign({}, base, { tracks, links: [], recent: [{ callsign: 'IU5HJU', node: 'IU5HJU', agoS: 74067, lat: 43.8, lon: 10.9, distanceKm: 1.5 }, { callsign: 'IU5HJU', node: 'IU5SEK', agoS: 100, lat: 43.8, lon: 10.9, distanceKm: 8.1 }, { callsign: 'IZ5FSN', node: 'IU5HJU', agoS: 3016, lat: 43.8, lon: 10.9, distanceKm: 3.2 }, { callsign: 'IK5PWR', node: 'IU5HJU', agoS: 12, lat: 43.8, lon: 10.9, distanceKm: 4 }] }), async page => {
    const v = await page.evaluate(() => [0, 12, 59, 60, 100, 3016, 3600, 3661, 74067, 90000, 259200].map(agoText));
    check(JSON.stringify(v) === JSON.stringify(['0 s', '12 s', '59 s', '1 min', '1 min 40 s', '50 min 16 s', '1 h', '1 h 1 min 1 s', '20 h 34 min 27 s', '1 g 1 h', '3 g']), 'agoText: ' + v.join(' | '));
    const t = await page.evaluate(() => document.body.innerText);
    check(!/\d{3,} s fa/.test(t), 'nella pagina non restano secondi in cifre grosse («74067 s fa»)');
    check(/20 h 34 min 27 s fa/.test(t) && /1 min 40 s fa/.test(t) && /50 min 16 s fa/.test(t) && /12 s fa/.test(t), 'ultime trasmissioni in ore, minuti e secondi');
  });
  await run(Object.assign({}, base, { tracks, links: [], recent: [{ callsign: 'IU5HJU', node: 'IU5SEK', agoS: 100, lat: 43.8, lon: 10.9, distanceKm: 8.1 }] }), async page => {
    check(await page.evaluate(() => { DBG; return agoText(100); }).then(x => x === '1 min 40 s', () => false), 'senza ?debug: niente secondi aggiunti');
  });
  await browser.close(); srv.close();
  console.log(fails ? 'FALLITE: ' + fails : 'tutto ok'); process.exit(fails ? 1 : 0);
})();
