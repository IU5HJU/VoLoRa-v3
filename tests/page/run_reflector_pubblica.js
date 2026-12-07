// Prova della pagina pubblica del reflector V3 (/): pulsanti piccoli su una riga, stazioni compatte di base (anche una sola), apertura con un tocco,
// chip da 9 stazioni, "Silenzio" compatto. La pagina e' quella della v2 con la patch reflector/mappa.patch (applicata qui a un file temporaneo).
//   node tests/page/run_reflector_pubblica.js [cartella-per-gli-screenshot]     (serve playwright e il submodule della v2)
const { chromium } = require('playwright');
const http = require('http'), fs = require('fs'), os = require('os'), path = require('path'), cp = require('child_process');
const root = path.resolve(__dirname, '../..');
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };
const shots = process.argv[2];

// la pagina: file della v2 + la parte di mappa.patch che lo riguarda
const v2file = path.join(root, 'third_party/VoLoRa-v2/tools/vlreflector_public.h');
if (!fs.existsSync(v2file)) { console.log('salto: manca il submodule della v2'); process.exit(0); }
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'vlpub-'));
fs.mkdirSync(path.join(tmp, 'tools')); fs.copyFileSync(v2file, path.join(tmp, 'tools/vlreflector_public.h'));
const mp = fs.readFileSync(path.join(root, 'reflector/mappa.patch'), 'utf8');
fs.writeFileSync(path.join(tmp, 'p.patch'), mp.slice(mp.indexOf('--- a/tools/vlreflector_public.h')));
cp.execFileSync('patch', ['-p1', '-d', tmp, '-i', 'p.patch'], { stdio: 'pipe' });
const hdr = fs.readFileSync(path.join(tmp, 'tools/vlreflector_public.h'), 'utf8');
const html = hdr.split('R"HTML(')[1].split(')HTML"')[0];

const cl = (i, extra) => Object.assign({ call: 'IK5N' + i, label: 'NODO_' + i, seenS: 5, upS: 120, downs: 0, rxDg: 100, lostDg: 0, rx: false, tx: false }, extra || {});
const base = { reflector: { name: 'prova.example:5400', mode: 'standard', uptimeS: 3600 }, talking: null, clients: [], recent: [], messages: [], listen: { enabled: false, listeners: [] } };
let status = base;

(async () => {
  const srv = http.createServer((req, res) => {
    const u = req.url.split('?')[0];
    if (u === '/status.json') { res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(status)); return; }
    res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' }); res.end(html);
  }).listen(0);
  const port = srv.address().port;
  const browser = await chromium.launch(process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {});
  const page = await browser.newPage({ viewport: { width: 390, height: 800 } });
  const errors = []; page.on('pageerror', e => errors.push(String(e)));
  const load = async (st, name) => {
    status = st; await page.goto(`http://127.0.0.1:${port}/`); await page.waitForSelector('#count:not(:empty)', { timeout: 5000 });
    if (shots) { fs.mkdirSync(shots, { recursive: true }); await page.screenshot({ path: path.join(shots, name + '.png') }); }
  };
  const top = sel => page.evaluate(s => { const e = document.querySelector(s); return e ? e.getBoundingClientRect().top : -1; }, sel);
  const h = sel => page.evaluate(s => { const e = document.querySelector(s); return e ? e.getBoundingClientRect().height : -1; }, sel);

  // una sola stazione: riga compatta, non scheda completa
  await load(Object.assign({}, base, { clients: [cl(1, { rx: true })] }), 'una-stazione');
  check(await page.locator('#clients .card.st.line').count() === 1 && await page.locator('#clients .card.st.open').count() === 0, 'una sola stazione: una riga compatta (non la scheda completa)');
  check((await h('#clients .card.st.line')) < 50, 'la riga della stazione e\' bassa (' + Math.round(await h('#clients .card.st.line')) + ' px)');
  check((await page.textContent('#clients')).includes('IK5N1') && (await page.textContent('#clients')).includes('NODO_1') && (await page.textContent('#clients')).includes('RX'), 'la riga ha nominativo, etichetta e RX');
  check(await page.isVisible('.mapbtn[href="mappa"]') && !(await page.isVisible('#listenlink')), 'pulsante della mappa visibile; «Ascolta dal web» nascosto se l\'ascolto non e\' attivo');
  check((await h('.mapbtn[href="mappa"]')) <= 40, 'il pulsante della mappa e\' basso (' + Math.round(await h('.mapbtn[href="mappa"]')) + ' px), una riga di testo');
  check((await top('#clients .card.st.line')) < 240, 'la prima stazione si vede nella parte alta dello schermo (y=' + Math.round(await top('#clients .card.st.line')) + ')');
  check(await page.getAttribute('.mapbtn[href="mappa"]', 'href') === 'mappa', 'il pulsante porta a /mappa (indirizzo relativo)');
  // un tocco la apre, un altro la richiude
  await page.click('#clients .card.st.line');
  check(await page.locator('#clients .card.st.open').count() === 1 && (await page.textContent('#clients')).includes('Collegato da'), 'un tocco apre la scheda completa');
  await page.click('#clients .card.st.open');
  check(await page.locator('#clients .card.st.line').count() === 1, 'un altro tocco la richiude');

  // ascolto attivo: i due pulsanti stanno sulla stessa riga
  await load(Object.assign({}, base, { clients: [cl(1), cl(2), cl(3)], listen: { enabled: true, listeners: [] } }), 'tre-stazioni-ascolto');
  const y1 = await top('.mapbtn[href="mappa"]'), y2 = await top('#listenlink');
  check(await page.isVisible('#listenlink') && Math.abs(y1 - y2) < 2, 'con l\'ascolto attivo i due pulsanti sono sulla stessa riga');
  check(await page.locator('#clients .card.st.line').count() === 3, 'tre stazioni: tre righe');
  check((await h('.btns')) <= 40, 'i pulsanti insieme occupano una riga (' + Math.round(await h('.btns')) + ' px)');
  check(await page.getAttribute('#listenlink', 'href') === 'ascolto', 'il pulsante dell\'ascolto porta a /ascolto');

  // da 9: chip
  await load(Object.assign({}, base, { clients: Array.from({ length: 10 }, (_, i) => cl(i + 1)) }), 'dieci-stazioni');
  check(await page.locator('#clients .chip').count() === 10 && await page.locator('#clients .card.st.line').count() === 0, 'da 9 stazioni: chip con pallino e nominativo');

  // trasmissione: la scheda resta grande; silenzio: compatta
  await load(Object.assign({}, base, { clients: [cl(1, { rx: true })], talking: { callsign: 'IU5HJU', durationS: 4, node: 'IK5N1', nodeLabel: 'NODO_1', distanceKm: 12.3 } }), 'trasmissione');
  check((await page.textContent('#now')).includes('In trasmissione') && (await h('#now')) > 90, 'in trasmissione la scheda resta ben visibile');
  await load(base, 'silenzio');
  check((await h('#now')) < 50, 'in silenzio la scheda e\' compatta (' + Math.round(await h('#now')) + ' px)');
  check(errors.length === 0, 'nessun errore nella pagina' + (errors.length ? ': ' + errors[0] : ''));
  await browser.close(); srv.close(); fs.rmSync(tmp, { recursive: true, force: true });
  console.log(fails ? 'FALLITE ' + fails + ' prove' : 'pagina pubblica del reflector: tutte le prove passate');
  process.exit(fails ? 1 : 0);
})();
