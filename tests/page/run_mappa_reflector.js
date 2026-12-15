// Prova della pagina pubblica /mappa del reflector (reflector/mappa_pubblica.html) con un /status.json finto: sola visualizzazione, nodi, trasmissione, Internet.
//   node tests/page/run_mappa_reflector.js
const { chromium } = require('playwright');
const http = require('http'), fs = require('fs'), path = require('path');
const root = path.resolve(__dirname, '../..');
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };
const status = {
  reflector: { name: 'prova', mode: 'standard', uptimeS: 5, apkUrl: 'https://example.org/volora.apk' },
  talking: { callsign: 'I0MA', durationS: 3, distanceKm: 12.3, lat: 43.95, lon: 11.3, node: 'N1', nodeLabel: 'Firenze' },
  clients: [
    { call: 'N1', lat: 43.78, lon: 11.25, rx: true, tx: false }, { call: 'N2', lat: 43.88, lon: 11.10, rx: false, tx: true },
    { call: 'N3', lat: 43.72, lon: 10.95, rx: false, tx: true, v3: true }, { call: 'N4<img src=x onerror=alert(1)>', lat: 44.0, lon: 11.37, rx: false, tx: false }, { call: 'SENZA', rx: false, tx: false }],
  routes: [{ orig: 'I0MA', dest: 'I0MC', agoS: 20, esito: 0, from: 'N1', to: 'N3' }, { orig: 'I0MB', dest: 'I0XX', agoS: 30, esito: 1, from: 'N2', to: '' }],
  recent: [{ callsign: 'I0MB', agoS: 40, node: 'N2', distanceKm: 5.1 }], messages: []
};
(async () => {
  const srv = http.createServer((req, res) => {
    const u = req.url.split('?')[0];
    const f = { '/mappa/leaflet.js': ['site/vendor/leaflet/leaflet.js', 'text/javascript'], '/mappa/leaflet.css': ['site/vendor/leaflet/leaflet.css', 'text/css'], '/mappa': ['reflector/mappa_pubblica.html', 'text/html'] }[u];
    if (f && u === '/mappa') { const t = fs.readFileSync(path.join(root, 'site/mappa-tracce.js'), 'utf8'); res.writeHead(200, { 'Content-Type': 'text/html' }); res.end(fs.readFileSync(path.join(root, f[0]), 'utf8').replace('<!--TRACCE-->', '<script>' + t + '</script>')); return; }      // come reflector/gen_map_header.py
    if (u === '/status.json') { res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(status)); return; }
    if (!f) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': f[1] }); fs.createReadStream(path.join(root, f[0])).pipe(res);
  }).listen(0);
  const port = srv.address().port;
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 390, height: 800 } });
  const errors = []; let dialog = false;
  page.on('pageerror', e => errors.push(String(e))); page.on('dialog', d => { dialog = true; d.dismiss(); });
  await page.route('https://tile.openstreetmap.org/**', r => r.abort());
  await page.goto(`http://127.0.0.1:${port}/mappa`);
  await page.waitForSelector('#map .mk', { timeout: 5000 });
  await page.waitForTimeout(400);
  check(await page.locator('#map .mk').count() === 5, 'nodi con posizione (4) e stazione che trasmette (1) sulla mappa; il nodo senza posizione no');
  check((await page.textContent('#stato')) === 'IN TRASMISSIONE', 'stato: in trasmissione');
  const mks = await page.locator('#map .mk').allTextContents();
  check(mks.includes('N1/N') && mks.includes('N2/N') && mks.includes('I0MA') && !mks.includes('N1') && !mks.includes('I0MA/N'), 'i nodi sono scritti CALL/N, la stazione mobile resta senza /N');
  check(await page.locator('#map .mk.v3').count() === 1 && (await page.locator('#map .mk.v3').textContent()) === 'N3/N' && await page.locator('#map .mk:not(.v3)').count() === 4, 'i nodi V3 (v3: true) hanno la classe v3, gli altri no');
  check(await page.evaluate(() => { const bg = t => { const e = [...document.querySelectorAll('#map .mk')].find(x => x.textContent === t); return getComputedStyle(e).backgroundColor; }; return bg('N3/N') === bg('N2/N'); }), 'un nodo V3 che trasmette ha il fondo rosso come gli altri TX (il bordo arancione dice V3)');
  check(await page.evaluate(() => nn('IU5HJU/N') + '|' + nn('iu5hju/n') + '|' + nn('IU5HJU') + '|' + nn('')) === 'IU5HJU/N|iu5hju/n|IU5HJU/N|', '/N non si raddoppia');
  check((await page.textContent('#info')).includes('I0MA → N1/N') && (await page.textContent('#info')).includes('N1/N → N3/N') && (await page.textContent('#info')).includes('I0MB · N2/N'), 'anche l\'elenco sotto la mappa scrive i nodi CALL/N');
  check(await page.locator('#map path.leaflet-interactive').count() === 4, 'tratte: stazione→nodo RX, RX→due nodi TX e il percorso V3 N1→N3 (4); la traccia ha un solo punto: solo l\'icona, nessuna linea');
  check((await page.textContent('#info')).includes('I0MA → I0MC · consegnato') && (await page.textContent('#info')).includes('destinatario non trovato'), 'i percorsi V3 sono elencati con l\'esito');
  check(await page.getAttribute('#apk', 'href') === 'https://example.org/volora.apk' && await page.isVisible('#apk'), 'il link per scaricare l\'APK compare');
  check((await page.textContent('#info')).includes('INTERNET'), 'la tratta via Internet e\' segnalata');
  // tracce (12/12/2026, come aprs.fi): la stazione che parla si sposta, i punti si uniscono con una retta; restano nel browser
  check(await page.evaluate(() => trk.count() === 1 && trk.visible(Date.now()).I0MA.length === 1), 'tracce: il primo punto di I0MA e\' registrato');
  status.talking.lat = 44.02; status.talking.lon = 11.42;                                  // circa 11 km piu' in la
  check(await page.waitForFunction(() => trk.count() === 2, null, { timeout: 6000 }).then(() => true, () => false), 'tracce: dopo lo spostamento il secondo punto e\' registrato');
  check(await page.locator('#map path.leaflet-interactive').count() === 5, 'tracce: 4 tratte e il pallino del primo punto (la linea della traccia non prende i tocchi); l\'ultimo punto e\' l\'icona');
  check(await page.locator('#map path[stroke-width="5"]').count() === 1 && await page.locator('#map path[fill="#E53935"]').count() === 1, 'tracce come aprs.fi: una linea spessa (5 px) e un pallino rosso per ogni punto che non e\' l\'ultimo');
  check(await page.locator('#map .car').count() === 1 && await page.locator('#map .mk.st').count() === 1, 'tracce: l\'icona (macchina) e il nominativo all\'ultima posizione');
  check(await page.evaluate(() => { const c = document.querySelector('#map .car').getBoundingClientRect(), l = document.querySelector('#map .mk.st').getBoundingClientRect(); return Math.abs((l.top + l.height / 2) - (c.top + c.height / 2)) <= 3 && l.left - (c.left + c.width / 2) <= 20 && l.left >= c.left; }), 'tracce: il nominativo sta accanto all\'icona (stessa altezza, a meno di 20 px), non lontano: a poco zoom una distanza grande in pixel sembra un altro luogo');
  check(await page.evaluate(() => { const e = document.querySelector('#map .mk:not(.st)'); const r = e.getBoundingClientRect(); return parseFloat(getComputedStyle(e).fontSize) <= 10.5 && r.height <= 17; }), 'etichette dei nodi piccole (font 10 px, altezza 15 px)');
  check(await page.evaluate(() => JSON.parse(localStorage.getItem('vl.refl.tracce') || 'null') !== null) || await page.waitForFunction(() => localStorage.getItem('vl.refl.tracce'), null, { timeout: 7000 }).then(() => true, () => false), 'tracce: restano nel browser (localStorage)');
  await page.selectOption('#tracce', '900000');
  check(await page.evaluate(() => trk.getWindow() === 900000 && localStorage.getItem('vl.refl.tracce.finestra') === '900000'), 'tracce: la finestra scelta vale subito e si ricorda');
  await page.selectOption('#tracce', '3600000');
  check(await page.evaluate(() => { document.getElementById('tracceno').click(); return trk.count() === 0 && !localStorage.getItem('vl.refl.tracce'); }) && await page.locator('#map path.leaflet-interactive').count() === 4, 'tracce: «Cancella» le toglie dalla mappa e dal browser');
  // traccia dalle ultime trasmissioni (14/12/2026): aprendo la pagina dopo, i punti gia' avvenuti si ricostruiscono da «recent»
  status.talking = null;
  status.recent = [{ callsign: 'I0MZ', agoS: 30, lat: 44.10, lon: 11.50 }, { callsign: 'I0MZ', agoS: 300, lat: 44.00, lon: 11.40 }];
  check(await page.waitForFunction(() => trk.count() === 2 && trk.visible(Date.now()).I0MZ && trk.visible(Date.now()).I0MZ.length === 2, null, { timeout: 6000 }).then(() => true, () => false), 'tracce: le ultime trasmissioni con posizione ricostruiscono la traccia');
  await page.evaluate(() => document.getElementById('tracceno').click());
  // segui una stazione (15/12/2026): un tocco sulla stazione e la mappa resta sulla sua ultima posizione, anche se la si sposta, finche' non si preme «Smetti di seguire»
  status.talking = { callsign: 'I0MF', durationS: 2, distanceKm: 8.1, lat: 43.9, lon: 11.2, node: 'N1' }; status.recent = [];
  await page.waitForFunction(() => trk.visible(Date.now()).I0MF, null, { timeout: 6000 });
  await page.waitForSelector('#map .mk.st', { timeout: 6000 });
  check(await page.isHidden('#follow'), 'segui: all\'inizio il banner non c\'e\'');
  await page.locator('#map .mk.st').first().click();
  check(await page.isVisible('#follow') && (await page.textContent('#followcall')).includes('I0MF') && await page.isVisible('#smetti'), 'segui: un tocco sulla stazione apre il banner «Segui I0MF» con «Smetti di seguire»');
  check(await page.evaluate(() => { const c = map.getCenter(); return Math.abs(c.lat - 43.9) < 0.002 && Math.abs(c.lng - 11.2) < 0.002; }), 'segui: la mappa si centra sull\'ultima posizione');
  check((await page.textContent('#info')).includes('Traccia') && (await page.textContent('#info')).includes('I0MF'), 'segui: la scheda in basso mostra la stazione e i punti della traccia');
  await page.evaluate(() => map.setView([40.0, 9.0], 9, { animate: false }));                             // chi guarda sposta la mappa altrove
  status.talking.lat = 43.95; status.talking.lon = 11.25;
  check(await page.waitForFunction(() => { const c = map.getCenter(); return Math.abs(c.lat - 43.95) < 0.002 && Math.abs(c.lng - 11.25) < 0.002; }, null, { timeout: 6000 }).then(() => true, () => false), 'segui: a ogni aggiornamento la mappa torna sull\'ultima posizione, anche se la stazione si e\' spostata e la mappa e\' stata mossa');
  await page.click('#smetti');
  check(await page.isHidden('#follow') && !(await page.textContent('#info')).includes('Smetti'), 'segui: «Smetti di seguire» toglie il banner e la scheda');
  await page.evaluate(() => map.setView([40.0, 9.0], 9, { animate: false }));
  status.talking.lat = 44.0; status.talking.lon = 11.3;
  await page.waitForFunction(() => trk.visible(Date.now()).I0MF.length >= 3, null, { timeout: 6000 });
  check(await page.evaluate(() => Math.abs(map.getCenter().lat - 40.0) < 0.5), 'segui: dopo «Smetti di seguire» la mappa non si muove piu\' da sola');
  await page.evaluate(() => { document.getElementById('tracceno').click(); });
  status.talking = null;
  // schermo sempre acceso (15/12/2026): la mappa lo chiede, lo riprende quando torna visibile, il chip lo spegne e lo accende
  const wlp = await browser.newPage({ viewport: { width: 390, height: 800 } });
  await wlp.addInitScript(() => { window.__wl = { req: 0, rel: 0 }; Object.defineProperty(navigator, 'wakeLock', { configurable: true, value: { request: async () => { window.__wl.req++; const l = {}; return { released: false, addEventListener: (t, f) => { l[t] = f; }, release: async () => { window.__wl.rel++; if (l.release) l.release(); } }; } } }); });
  await wlp.route('https://tile.openstreetmap.org/**', r => r.abort());
  await wlp.goto(`http://127.0.0.1:${port}/mappa`);
  check(await wlp.waitForFunction(() => window.__wl.req === 1, null, { timeout: 3000 }).then(() => true, () => false) && await wlp.isVisible('#wl') && (await wlp.textContent('#wl')) === 'Schermo acceso', 'schermo acceso: la mappa lo chiede all\'apertura e il chip lo dice');
  await wlp.click('#wl');
  check(await wlp.waitForFunction(() => window.__wl.rel === 1, null, { timeout: 3000 }).then(() => true, () => false) && (await wlp.textContent('#wl')) === 'Schermo normale', 'schermo acceso: il chip lo spegne (rilascia il blocco)');
  await wlp.click('#wl');
  check(await wlp.waitForFunction(() => window.__wl.req === 2, null, { timeout: 3000 }).then(() => true, () => false) && await wlp.evaluate(() => localStorage.getItem('vl.mappa.schermo') === '1'), 'schermo acceso: un altro tocco lo riaccende e si ricorda');
  await wlp.close();
  // la legenda (09/12/2026): sul telefono (390 px) parte chiusa, il pulsante la apre; dice colori, frequenza e linee; resta anche quando l'elenco sotto cambia
  check(await page.isVisible('#legbtn') && !(await page.isVisible('#legenda')), 'legenda: sul telefono parte chiusa, il pulsante Legenda si vede');
  await page.click('#legbtn');
  const lt = await page.textContent('#legenda');
  check(await page.isVisible('#legenda') && ['nodo v2', 'nodo V3', 'frequenza', 'riceve in radio', 'trasmettono', 'stazione che parla', 'collegamento radio', 'collegamento via Internet'].every(x => lt.includes(x)), 'legenda: colori dei nodi, frequenza, ruoli e le due linee');
  check(await page.evaluate(() => { const r = document.getElementById('legenda').getBoundingClientRect(); return r.left >= 0 && r.right <= innerWidth && r.top >= 0 && r.bottom <= innerHeight; }), 'legenda: entra nello schermo del telefono');
  await page.click('#legchiudi');
  check(!(await page.isVisible('#legenda')), 'legenda: si chiude');
  await page.click('#legbtn');
  const wide = await browser.newPage({ viewport: { width: 1200, height: 800 } });
  await wide.route('https://tile.openstreetmap.org/**', r => r.abort());
  await wide.goto(`http://127.0.0.1:${port}/mappa`);
  await wide.waitForSelector('#map .mk', { timeout: 5000 });
  check(await wide.isVisible('#legenda'), 'legenda: sul PC parte aperta');
  await wide.close();
  check(!dialog, 'un nominativo con HTML non viene eseguito');
  const z = await page.evaluate(() => map.getZoom());
  check(z >= 8 && z <= 14, 'zoom adattato ai partecipanti: ' + z);
  check(errors.length === 0, 'nessun errore JS ' + errors.join('|'));
  await browser.close(); srv.close();
  console.log(fails ? fails + ' prove fallite' : 'mappa pubblica del reflector: tutte le prove passate');
  process.exit(fails ? 1 : 0);
})();
