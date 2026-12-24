// Prova della pagina di installazione del firmware V3 (site/configura.html): logica della pagina, non il flasher (esp-web-tools e' sostituito da un componente vuoto).
//   node tests/page/run_v3.js <cartella-del-sito> [cartella-per-le-schermate]
const { chromium } = require('playwright');
const http = require('http');
const fs = require('fs');
const path = require('path');

const site = path.resolve(process.argv[2] || '_site');
const shots = process.argv[3] ? path.resolve(process.argv[3]) : null;
const types = { '.html': 'text/html', '.json': 'application/json', '.bin': 'application/octet-stream' };
const ENVS = ['mobile_voce_t3', 'mobile_voce_tbeam1262', 'mobile_voce_tbeam1278', 'mobile_voce_heltec_v3', 'nodo_t3'];
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };

(async () => {
  // il sito assemblato: ogni firmware ha le quattro parti e un manifest con gli indirizzi giusti
  for (const e of ENVS) {
    const d = path.join(site, 'firmware-v3', e);
    const m = JSON.parse(fs.readFileSync(path.join(d, 'manifest.json'), 'utf8'));
    const parts = m.builds[0].parts;
    check(parts.map(p => p.offset).join() === (e === 'mobile_voce_heltec_v3' ? '0,32768,57344,65536' : '4096,32768,57344,65536') && m.builds[0].chipFamily === (e === 'mobile_voce_heltec_v3' ? 'ESP32-S3' : 'ESP32') && parts.map(p => p.path).join() === 'bootloader.bin,partitions.bin,boot_app0.bin,firmware.bin', `${e}: manifest con le quattro parti agli indirizzi giusti (0x1000 o, per ESP32-S3, 0x0; poi 0x8000, 0xe000, 0x10000)`);
    check(parts.every(p => fs.existsSync(path.join(d, p.path))) && m.new_install_prompt_erase === true, `${e}: i quattro file ci sono e il flasher offre la scelta «cancella la scheda» (di base spenta: le impostazioni restano)`);
  }
  const server = http.createServer((req, res) => {
    const p = path.join(site, decodeURIComponent(req.url.split('?')[0]));
    if (!p.startsWith(site) || !fs.existsSync(p) || fs.statSync(p).isDirectory()) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': types[path.extname(p)] || 'text/plain' });
    fs.createReadStream(p).pipe(res);
  }).listen(0);
  const port = server.address().port;
  const browser = await chromium.launch(process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {});
  const stub = r => r.fulfill({ contentType: 'text/javascript', body: "customElements.define('esp-web-install-button', class extends HTMLElement {});" });
  for (const scheme of ['light', 'dark']) {
    const ctx = await browser.newContext({ viewport: { width: 390, height: 900 }, colorScheme: scheme });
    const page = await ctx.newPage();
    const errors = [];
    page.on('pageerror', e => errors.push(String(e)));
    page.on('console', m => { if (m.type() === 'error' && !/Failed to load resource/.test(m.text())) errors.push(m.text()); });
    await page.route('**/esp-web-tools@*/**', stub);
    await page.goto(`http://127.0.0.1:${port}/configura.html`);
    await page.waitForFunction(() => !document.getElementById('ver').textContent.includes('…'));
    check(/Versione: .* \(commit [0-9a-f]{7}\)/.test(await page.textContent('#ver')), `[${scheme}] versione mostrata`);
    check(await page.getAttribute('#installer', 'manifest') === 'firmware-v3/mobile_voce_t3/manifest.json', `[${scheme}] manifest iniziale: voce V3 + dati V3 su T3`);
    for (const e of ENVS) {
      await page.selectOption('#board', e);
      check(await page.getAttribute('#installer', 'manifest') === `firmware-v3/${e}/manifest.json` && (await page.textContent('#desc')).length > 20, `[${scheme}] ${e}: manifest e descrizione`);
    }
    await page.selectOption('#board', 'mobile_voce_t3');
    check(!/mobile_t3|bench_|ble_sim/.test(await page.textContent('#board')) && (await page.$$('#board option')).length === 5, `[${scheme}] la scelta ha i quattro firmware mobile voce V2 + dati V3 e il nodo`);
    check(await page.isHidden('#missing'), `[${scheme}] con il firmware pubblicato l'avviso di mancanza non compare`);
    const text = await page.textContent('body');
    check(/Studio/.test(text) && /20 dBm BOOST/.test(text) && /antenna/i.test(text), `[${scheme}] la pagina dice che e' uno studio, parla del BOOST dal menu e dell'antenna`);
    check(/releases\/download\/chat-dev\/VoLoRa-Chat\.apk/.test(await page.content()) && !/VoLoRa-V3\.apk/.test(await page.content()) && /studio|sviluppo/i.test(text), `[${scheme}] la pagina ha il collegamento a VoLoRa Chat e non alla vecchia app`);
    check(/le impostazioni salvate nella scheda restano/.test(text), `[${scheme}] la pagina dice che le impostazioni restano`);
    check(/Erase device/.test(text) && /Aggiornare o ripartire da zero/.test(text) && /scheda da zero/.test(text) && await page.isVisible('#scelta_cancella'), `[${scheme}] la pagina spiega la casella «Erase device»: aggiornare (impostazioni intatte) o scheda da zero`);
    // un solo percorso: i quattro passi nella stessa pagina, in ordine, e i collegamenti dal passo all'altro
    const ids = await page.$$eval('section[id^=passo]', e => e.map(x => x.id));
    check(ids.join() === 'passo1,passo2,passo3,passo4', `[${scheme}] i quattro passi (scegli, installa, configura, usa) sono nella stessa pagina: ${ids.join()}`);
    check(await page.isVisible('#installer') && await page.isVisible('#connect') && (await page.$$eval('ol.passi a', a => a.map(x => x.getAttribute('href')))).join() === '#passo1,#passo2,#passo3,#passo4', `[${scheme}] installazione e collegamento per la configurazione sono nella stessa pagina, con l'indice dei passi`);
    check(await page.isVisible('#dopo_mobile') && await page.isHidden('#dopo_nodo') && (await page.textContent('#ruolo')) === 'mobile', `[${scheme}] scheda mobile: il passo 4 parla dell'app e del telefono`);
    await page.selectOption('#board', 'nodo_t3');
    check(await page.isHidden('#dopo_mobile') && await page.isVisible('#dopo_nodo') && (await page.textContent('#ruolo')) === 'nodo', `[${scheme}] scheda nodo: il passo 4 parla della pagina sulla rete di casa e del reflector`);
    await page.selectOption('#board', 'mobile_voce_t3');
    check(await page.isHidden('#installato'), `[${scheme}] prima dell'installazione non compare «installato»`);
    await page.evaluate(() => document.getElementById('installer').dispatchEvent(new CustomEvent('state-changed', { detail: { state: 'finished' } })));
    check(await page.isVisible('#installato') && /passo 3/.test(await page.textContent('#installato')), `[${scheme}] a installazione finita la pagina manda al passo 3 (configura)`);
    const nav = await page.$$eval('nav a', a => a.map(x => x.getAttribute('href')));
    check(nav.join() === 'index.html,configura.html,modi.html' && await page.getAttribute('nav a[aria-current]', 'href') === 'configura.html', `[${scheme}] la barra del sito collega le pagine e segna quella corrente`);
    check(await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth), `[${scheme}] nessuno scorrimento orizzontale a 390 px`);
    check(errors.length === 0, `[${scheme}] nessun errore in console${errors.length ? ': ' + errors.join(' | ') : ''}`);
    if (shots) { fs.mkdirSync(shots, { recursive: true }); await page.screenshot({ path: path.join(shots, `pagina-v3-${scheme}.png`), fullPage: true }); }
    await ctx.close();
  }
  // firmware non pubblicato: compare l'avviso con il comando per compilarlo
  fs.renameSync(path.join(site, 'firmware-v3/mobile_voce_tbeam1278/manifest.json'), path.join(site, 'firmware-v3/mobile_voce_tbeam1278/manifest.off'));
  const ctx = await browser.newContext();
  const page = await ctx.newPage();
  await page.route('**/esp-web-tools@*/**', stub);
  await page.goto(`http://127.0.0.1:${port}/configura.html`);
  await page.selectOption('#board', 'mobile_voce_tbeam1278');
  await page.waitForFunction(() => !document.getElementById('missing').hidden);
  check((await page.textContent('#missing')).includes('pio run -e mobile_voce_tbeam1278 -t upload'), 'firmware mancante: avviso con il comando di PlatformIO');
  fs.renameSync(path.join(site, 'firmware-v3/mobile_voce_tbeam1278/manifest.off'), path.join(site, 'firmware-v3/mobile_voce_tbeam1278/manifest.json'));
  await browser.close();
  server.close();
  if (fails) { console.log(`${fails} prove fallite`); process.exit(1); }
  console.log('pagina firmware V3: tutte le prove passate');
})();
