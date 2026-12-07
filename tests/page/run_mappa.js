// Prova della pagina della mappa (site/mappa.html) nel browser, con dati simulati.
//   node tests/page/run_mappa.js <cartella-del-sito> [cartella-per-gli-screenshot]
const { chromium } = require('playwright');
const http = require('http'), fs = require('fs'), path = require('path');
const site = path.resolve(process.argv[2] || 'site');
const shots = process.argv[3] ? path.resolve(process.argv[3]) : null;
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };
const types = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.png': 'image/png' };
(async () => {
  const server = http.createServer((req, res) => {
    const p = path.join(site, decodeURIComponent(req.url.split('?')[0]));
    if (!p.startsWith(site) || !fs.existsSync(p) || fs.statSync(p).isDirectory()) { res.writeHead(404); return res.end(); }
    res.writeHead(200, { 'content-type': types[path.extname(p)] || 'application/octet-stream' }); res.end(fs.readFileSync(p));
  }).listen(0);
  const base = 'http://127.0.0.1:' + server.address().port;
  const browser = await chromium.launch();
  for (const v of ['pc', 'mobile']) {
    const ctx = await browser.newContext(v === 'pc' ? { viewport: { width: 1280, height: 800 } }
      : { viewport: { width: 390, height: 780 }, hasTouch: true, isMobile: true, deviceScaleFactor: 2 });
    const page = await ctx.newPage();
    const errors = [];
    page.on('pageerror', e => errors.push(String(e)));
    // i tile OSM non servono alla prova (e la rete puo' mancare): si rispondono con un quadrato vuoto
    await page.route('https://tile.openstreetmap.org/**', r => r.abort());
    page.on('console', m => { if (m.type() === 'error' && !/tile\.openstreetmap|ERR_FAILED|net::/.test(m.text())) errors.push(m.text()); });
    await page.goto(base + '/mappa.html?v=' + v + '&speed=4&anim=0&seed=3');
    check(await page.evaluate(() => window.__mappa.view) === v, v + ': vista scelta');
    check(await page.locator('.leaflet-marker-icon .st').count() === 10, v + ': 10 stazioni sulla mappa');
    check(await page.locator('.st.nodo').count() === 4 && await page.locator('.st.mobile').count() === 5 && await page.locator('.st.reflector').count() === 1, v + ': simboli per tipo (4 nodi, 5 mobili, 1 reflector)');
    // aspetta di vedere una tratta via Internet e una solo radio
    let sawNet = false, sawRadio = false, sawColor = false, sawGlobe = false, shotDone = false;
    for (let i = 0; i < 80 && !(sawNet && sawRadio && sawColor && sawGlobe && shotDone); i++) {
      await page.waitForTimeout(250);
      const s = await page.evaluate(() => ({
        dash: document.querySelectorAll('path.leaflet-interactive[stroke-dasharray]').length,
        solid: [...document.querySelectorAll('path.leaflet-interactive')].filter(p => !p.getAttribute('stroke-dasharray')).length,
        col: document.querySelectorAll('.st.tx').length, globe: document.querySelectorAll('.globe').length,
        live: Object.keys(window.__mappa.state.active).length
      }));
      if (s.dash) sawNet = true; if (s.solid) sawRadio = true; if (s.col) sawColor = true; if (s.globe) sawGlobe = true;
      if (shots && s.dash && s.live && !shotDone) { await page.screenshot({ path: path.join(shots, 'mappa-' + v + '.png') }); shotDone = true; }
    }
    check(sawNet, v + ': tratta via Internet tratteggiata');
    check(sawRadio, v + ': tratta radio continua');
    check(sawColor, v + ': la stazione che trasmette cambia colore');
    check(sawGlobe, v + ': icona Internet sulla tratta');
    check((await page.locator('#log .ev').count()) > 0, v + ': registro delle trasmissioni');
    check((await page.locator('#now .badge, #log .badge').filter({ hasText: 'INTERNET' }).count()) > 0, v + ': etichetta INTERNET nel pannello');
    if (v === 'pc') {
      await page.check('#fnet');
      await page.waitForTimeout(300);
      const nonNet = await page.locator('#log .badge.radio').count();
      check(nonNet === 0, 'pc: filtro "solo Internet" nasconde le tratte radio nel registro');
      check(await page.locator('#stations .row').count() === 10, 'pc: elenco delle 10 stazioni');
    } else {
      check(await page.locator('#stations').isHidden(), 'mobile: elenco stazioni non in pagina');
      const h = await page.evaluate(() => document.getElementById('panel').getBoundingClientRect().height / innerHeight);
      check(h < 0.4, 'mobile: la scheda occupa meno del 40% dello schermo (' + h.toFixed(2) + ')');
    }
    // quando c'e' una trasmissione: riga di qualita' nel pannello
    for (let i = 0; i < 40 && !(await page.locator('#now .q').count()); i++) await page.waitForTimeout(250);
    check((await page.locator('#now .q').innerText()).length > 3, v + ': riga di qualita (SNR, persi in rete) nella trasmissione in corso');
    if (v === 'pc') {
      // storico: scelgo una trasmissione dal registro, vedo il dettaglio tratto per tratto
      for (let i = 0; i < 60 && !(await page.locator('#log .ev').count()); i++) await page.waitForTimeout(250);
      await page.locator('#log .ev').first().click();
      check(await page.locator('#detailbox').isVisible(), 'pc: dettaglio della trasmissione scelta');
      check((await page.locator('#detail .seg').count()) >= 1, 'pc: tratti con mezzo e qualita nel dettaglio');
      check((await page.locator('#stat').innerText()).includes('REPLAY'), 'pc: stato REPLAY');
      check(await page.locator('#track .tk.sel').count() === 1, 'pc: tacca scelta sulla barra del tempo');
      check(await page.locator('#play').isVisible(), 'pc: pulsante di riproduzione');
      await page.click('#play'); await page.waitForTimeout(900);
      if (shots) await page.screenshot({ path: path.join(shots, 'mappa-pc-replay.png') });
      await page.click('#golive');
      check(!(await page.locator('#detailbox').isVisible()) && (await page.locator('#stat').innerText()).includes('ONLINE'), 'pc: ritorno in diretta');
      await page.click('.leaflet-marker-icon >> nth=0', { force: true }).catch(() => {});
    } else {
      // scheda a scomparsa: legenda, opzioni e stazioni
      await page.click('#p-leg');
      check(await page.locator('#stations').isVisible() && await page.locator('#legend').isVisible(), 'mobile: la scheda aperta mostra legenda e stazioni');
      check(await page.locator('#mlab').isVisible(), 'mobile: opzione nominativi');
      if (shots) await page.screenshot({ path: path.join(shots, 'mappa-mobile-legenda.png') });
      await page.click('#p-close');
      check(await page.locator('#stations').isHidden(), 'mobile: scheda richiusa');
      await page.click('#p-net');
      check((await page.locator('#p-net').getAttribute('aria-pressed')) === 'true', 'mobile: filtro Solo Internet');
      await page.click('#p-all');
    }
    // vista offline: solo radio, niente reflector, nodi dalla rubrica
    await page.click(v === 'pc' ? '#stat' : '#chipon');
    check(await page.evaluate(() => window.__mappa.isOffline()), v + ': passa a offline');
    check(await page.locator('#banner').isVisible(), v + ': banner OFFLINE');
    check(await page.locator('.st.reflector').count() === 0, v + ': offline: il reflector non si vede');
    check(await page.locator('.me-dot').count() === 1, v + ': offline: la propria posizione');
    check(await page.locator('.st.nodo.rubrica').count() >= 1, v + ': offline: nodi tratteggiati (da rubrica)');
    let heardOnce = false, anyNet = false;
    for (let i = 0; i < 100 && !heardOnce; i++) {
      await page.waitForTimeout(250);
      anyNet = anyNet || (await page.locator('path[stroke-dasharray], .globe').count()) > 0;
      heardOnce = (await page.locator('#now .ev').count()) > 0;
      if (heardOnce && shots) { await page.waitForTimeout(800); await page.screenshot({ path: path.join(shots, 'mappa-' + v + '-offline.png') }); }
    }
    await page.waitForTimeout(900);   // l'animazione dello zoom deve finire
    const z = await page.evaluate(() => window.__mappa.map.getZoom());
    console.log('   zoom offline ' + z);
    check(z >= 10, v + ': offline: la mappa mostra l\'area locale (zoom ' + z + ')');
    check(heardOnce, v + ': offline: ascolta una trasmissione locale');
    check(!anyNet, v + ': offline: nessuna tratta Internet');
    check(await page.locator('#offnote').isVisible(), v + ': offline: avviso "vedi solo cio che senti"');
    await page.click('#goon');
    check(!(await page.evaluate(() => window.__mappa.isOffline())) && await page.locator('.st.reflector').count() === 1, v + ': ritorno online');
    // auto-rilevamento senza ?v
    const p2 = await ctx.newPage();
    p2.on('pageerror', e => errors.push(String(e)));
    await p2.route('https://tile.openstreetmap.org/**', r => r.abort());
    await p2.goto(base + '/mappa.html');
    check(await p2.evaluate(() => window.__mappa.view) === v, v + ': riconoscimento automatico della vista');
    check(errors.length === 0, v + ': nessun errore JavaScript' + (errors.length ? ' ' + errors.join(' | ') : ''));
    await ctx.close();
  }
  await browser.close(); server.close();
  console.log(fails ? '\n' + fails + ' FALLITI' : '\ntutto ok');
  process.exit(fails ? 1 : 0);
})();
