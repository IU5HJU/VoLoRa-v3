// Prova dell'ABORT dal nodo nella pagina del telefono (site/telefono.html, E_ABORT 0x96) con la scheda finta.   node tests/page/run_telefono_abort.js <cartella-del-sito>
const { chromium } = require('playwright');
const http = require('http'), fs = require('fs'), path = require('path');
let site = path.resolve(process.argv[2] || '_site');
// La pagina del telefono non e' piu' pubblicata (25/12/2026: nel sito c'e' solo un rimando alla Home): serve ancora alla vecchia app e a queste prove, quindi si prende dal repository.
try { if (/http-equiv="refresh"/.test(require('fs').readFileSync(path.join(site, 'telefono.html'), 'utf8'))) site = path.resolve(__dirname, '..', '..', 'site'); } catch (e) { /* si usa la cartella data */ }
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };
const MOCK = require('./mock_board.js');
(async () => {
  const server = http.createServer((req, res) => {
    const p = path.join(site, decodeURIComponent(req.url.split('?')[0]));
    if (!p.startsWith(site) || !fs.existsSync(p) || fs.statSync(p).isDirectory()) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': p.endsWith('.js') ? 'text/javascript' : p.endsWith('.css') ? 'text/css' : 'text/html' }); fs.createReadStream(p).pipe(res);
  }).listen(0);
  const port = server.address().port;
  const browser = await chromium.launch(process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {});
  for (const scheme of ['light']) {
    const ctx = await browser.newContext({ viewport: { width: 390, height: 900 }, colorScheme: scheme });
    const page = await ctx.newPage(); const errors = [];
    page.on('pageerror', e => errors.push(String(e)));
    await page.addInitScript(MOCK);
    await page.addInitScript(() => { window.__notifiche = []; window.__notifica = (t, x) => window.__notifiche.push([t, x]); });
    await page.goto(`http://127.0.0.1:${port}/telefono.html`);
    const wait = (cond, ms = 6000) => page.waitForFunction(cond, null, { timeout: ms }).then(() => true, () => false);
    await page.click('#connetti');
    check(await wait(() => window.__tel.info && window.__tel.info.chip === 'SX1278'), 'collegata');
    await page.fill('#loc', 'jn53ab'); await page.click('#usaloc');
    check(await wait(() => window.__board.pos), 'posizione mandata alla scheda');
    await page.fill('#testo', 'Ciao dal telefono, qui IU5HJU'); await page.fill('#dest', 'ik5xyz');
    await page.evaluate(() => { window.__telFast = true; const b = window.__board; b.voiceMode = false; b.askMode = false; b.beginCount = 0; b.abortPlan = [[3, 0]]; });
    // ABORT dal nodo (16/12/2026): riprova 0 = definitivo; riprova N = la pagina aspetta e rimanda da capo; dopo 3 interruzioni rinuncia
    await page.click('#invia');
    check(await wait(() => /Non conviene riprovare/.test(document.getElementById('inviomsg').textContent), 20000) && /memoria del nodo è piena/.test(await page.textContent('#inviomsg')) && await page.evaluate(() => window.__board.beginCount) === 1, `ABORT con riprova 0: motivo detto, nessun nuovo tentativo`);
    await page.evaluate(() => { const b = window.__board; b.beginCount = 0; b.abortPlan = [[6, 1], [2, 1]]; });
    await page.click('#invia');
    check(await wait(() => window.__board.beginCount >= 3 && window.__tel.tx.state !== 'attesa' && window.__tel.tx.state !== 'begin', 30000), `ABORT con riprova 1 s: due tentativi rimandati da capo, poi l'invio riesce o finisce`);
    check(await page.evaluate(() => window.__board.beginCount) === 3 && await page.evaluate(() => window.__board.abortPlan.length) === 0, `il nuovo tentativo e' lo stesso invio rimandato (3 BEGIN in tutto)`);
    await page.evaluate(() => { const b = window.__board; b.beginCount = 0; b.abortPlan = [[2, 1], [2, 1], [2, 1], [2, 1]]; });
    await wait(() => ['done', 'error'].includes(window.__tel.tx.state), 45000);
    await page.click('#invia');
    check(await wait(() => /Rinuncio dopo 3 tentativi/.test(document.getElementById('inviomsg').textContent), 30000) && await page.evaluate(() => window.__board.beginCount) === 3, `dopo 3 interruzioni la pagina rinuncia`);
    await page.evaluate(() => { const b = window.__board; b.beginCount = 0; b.abortPlan = [[2, 200]]; window.__telFast = false; });
    await page.click('#invia');
    check(await wait(() => window.__tel.tx.state === 'attesa', 20000), `riprova 200 s: la pagina aspetta`);
    await page.click('#annulla');
    check(await wait(() => window.__tel.tx.state === 'done') && /Annullato: non riprovo/.test(await page.textContent('#inviomsg')), `«Annulla» durante l'attesa: nessun nuovo tentativo`);
    await page.evaluate(() => { window.__board.abortPlan = []; window.__telFast = true; });

    check(errors.length === 0, `nessun errore nella console: ${errors.join(' | ')}`);
    await ctx.close();
  }
  await browser.close(); server.close();
  console.log(fails ? `${fails} prove fallite` : 'pagina telefono, ABORT dal nodo: tutte le prove passate');
  process.exit(fails ? 1 : 0);
})();
