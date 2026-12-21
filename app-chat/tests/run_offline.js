// Prova «SENZA INTERNET» di VoLoRa Chat (regola ferma di CLAUDE.md, 21/12/2026): la pagina si apre e funziona con OGNI richiesta di rete bloccata, e il codice di web/ non contiene
// indirizzi http/https. Percorre le schermate: elenco, apertura di una chat, testo, registrazione finta con il microfono, indietro.
//   node tests/run_offline.js
const { chromium } = require('playwright');
const fs = require('fs'), path = require('path');
const root = path.resolve(__dirname, '..');
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };

// 1) nessun indirizzo di rete scritto nel codice
const web = path.join(root, 'web');
const bad = [];
fs.readdirSync(web).forEach(f => { const t = fs.readFileSync(path.join(web, f), 'utf8'); (t.match(/(https?|wss?):\/\/[^\s"')<]+/g) || []).forEach(u => bad.push(f + ': ' + u)); });
check(bad.length === 0, 'nel codice di web/ nessun indirizzo http/https/ws' + (bad.length ? ': ' + bad.join(' | ') : ''));

(async () => {
  const browser = await chromium.launch(process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {});
  const ctx = await browser.newContext({ viewport: { width: 390, height: 780 }, hasTouch: true, offline: true });
  const net = [];
  await ctx.route('**/*', route => { const u = route.request().url(); if (u.startsWith('file:') || u.startsWith('data:') || u.startsWith('about:')) route.continue(); else { net.push(u); route.abort(); } });
  const page = await ctx.newPage();
  const errs = []; page.on('pageerror', e => errs.push(String(e))); page.on('console', m => { if (m.type() === 'error') errs.push(m.text()); });
  await page.goto('file://' + path.join(root, 'web', 'index.html'));
  check(await page.locator('#list .it').count() === 5, 'senza rete: l\'elenco mostra le 5 chat');
  check((await page.textContent('#list')).includes('IZ5FSN') && (await page.textContent('#list')).includes('CQ'), 'i nominativi e la chat CQ ci sono');
  await page.click('#list .it >> nth=0');
  check(await page.isVisible('#s-chat') && (await page.textContent('#c-name')) === 'IZ5FSN', 'si apre la conversazione con IZ5FSN');
  check(await page.locator('#msgs .b').count() >= 4 && await page.locator('#msgs .vm').count() >= 3, 'le bolle: vocali e testo');
  check((await page.textContent('#msgs')).includes('incompleto'), 'il vocale incompleto e\' segnalato');
  await page.fill('#txt', 'Prova senza rete'); await page.press('#txt', 'Enter');
  check((await page.textContent('#msgs')).includes('Prova senza rete'), 'un testo si aggiunge alla chat');
  const mic = await page.locator('#mic').boundingBox();
  await page.mouse.move(mic.x + mic.width / 2, mic.y + mic.height / 2); await page.mouse.down();
  await page.waitForTimeout(1300);
  check(await page.isVisible('#rec') && /^0:0[1-2]$/.test(await page.textContent('#rec-t')), 'tenendo premuto il microfono compare la registrazione con il tempo');
  check(/Codec2 1200: circa \d/.test(await page.textContent('#rec-est')), 'la stima dei byte e del tempo e\' mostrata');
  await page.mouse.up();
  check(!(await page.isVisible('#rec')) && (await page.locator('#msgs .b.out .vm').count()) >= 2, 'rilasciando il vocale si aggiunge alla chat');
  await page.waitForTimeout(4200);
  check((await page.textContent('#msgs')).includes('\u2713\u2713'), 'l\'invio finto arriva a consegnato');
  // annullare scorrendo
  const n0 = await page.locator('#msgs .b').count();
  await page.mouse.move(mic.x + mic.width / 2, mic.y + mic.height / 2); await page.mouse.down(); await page.waitForTimeout(900); await page.mouse.move(mic.x - 150, mic.y + mic.height / 2); await page.mouse.up();
  check(await page.locator('#msgs .b').count() === n0, 'scorrendo a sinistra la registrazione si annulla');
  await page.click('#back');
  check(await page.isVisible('#s-list') && await page.locator('#list .it').count() === 5, 'indietro: torna l\'elenco');
  check(net.length === 0, 'NESSUNA richiesta di rete tentata' + (net.length ? ': ' + net.join(' | ') : ''));
  check(errs.length === 0, 'nessun errore nella pagina' + (errs.length ? ': ' + errs.join(' | ') : ''));
  await browser.close();
  console.log(fails ? 'FALLITE: ' + fails : 'VoLoRa Chat senza Internet: tutte le prove passate'); process.exit(fails ? 1 : 0);
})();
