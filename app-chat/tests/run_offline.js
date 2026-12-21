// Prova «SENZA INTERNET» di VoLoRa Chat (regola ferma di CLAUDE.md, 21/12/2026): la pagina si apre e funziona con OGNI richiesta di rete bloccata, e il codice di web/ non contiene
// indirizzi http/https. Percorre le schermate sopra la memoria vera: elenco vuoto, esempio, conversazione, testo in coda che sopravvive al ricaricamento, bozza, registrazione (solo aspetto),
// nuova chat, riprova, esportazione, cancellazione, importazione.
//   node tests/run_offline.js
const { chromium } = require('playwright');
const fs = require('fs'), os = require('os'), path = require('path');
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
  const ctx = await browser.newContext({ viewport: { width: 390, height: 780 }, hasTouch: true, offline: true, acceptDownloads: true });
  const net = [];
  await ctx.route('**/*', route => { const u = route.request().url(); if (u.startsWith('file:') || u.startsWith('data:') || u.startsWith('about:') || u.startsWith('blob:')) route.continue(); else { net.push(u); route.abort(); } });
  const page = await ctx.newPage();
  const errs = []; page.on('pageerror', e => errs.push(String(e))); page.on('console', m => { if (m.type() === 'error') errs.push(m.text()); });
  const items = () => page.locator('#list .it');
  const enter = async (sel) => { await page.click(sel); await page.waitForSelector('#s-chat.on #msgs .b, #s-chat.on #msgs .empty'); await page.waitForTimeout(150); };
  const openMenu = async (label) => { await page.click('#menu'); await page.click('#modal .mi:has-text("' + label + '")'); };
  await page.goto('file://' + path.join(root, 'web', 'index.html'));
  await page.waitForSelector('#list .empty');

  check(await items().count() === 0 && (await page.textContent('#list')).includes('Nessuna chat') && (await page.textContent('#mem')).includes('0 messaggi'), 'senza rete e senza messaggi: elenco vuoto e memoria a zero');
  await openMenu('Carica un esempio'); await page.waitForSelector('#list .it');
  check(await items().count() === 5, 'l\'esempio carica 5 chat');
  const lt = await page.textContent('#list');
  check(lt.includes('IZ5FSN') && lt.includes('CQ \u00b7 tutti') && lt.includes('IU5SEK/N') && lt.includes('IK5PWR') && lt.includes('IU5HJU/N'), 'i nominativi e la chat CQ ci sono');
  check(await page.locator('#list .bd').count() >= 2 && (await page.textContent('#mem')).includes('8 messaggi'), 'non letti e memoria (8 messaggi)');

  await enter('#list .it >> nth=0');
  check(await page.isVisible('#s-chat') && (await page.textContent('#c-name')) === 'IZ5FSN', 'si apre la conversazione con IZ5FSN (la piu\' recente)');
  check(await page.locator('#msgs .b').count() === 4 && await page.locator('#msgs .vm').count() === 2 && await page.locator('#msgs .fl').count() === 1, 'le bolle: 2 vocali, 1 file, 1 testo');
  check(await page.locator('#msgs .play[disabled]').count() === 2, 'il tasto play e\' spento (il codec arriva con il passo 4)');
  check((await page.textContent('#msgs')).includes('Oggi') && (await page.textContent('#msgs')).includes('percorso-sabato.gpx'), 'etichetta del giorno e nome del file');

  await page.fill('#txt', 'Prova senza rete');
  check(await page.isVisible('#send') && !(await page.isVisible('#mic')), 'scrivendo il microfono lascia il posto a «invia»');
  await page.click('#send'); await page.waitForTimeout(300);
  check((await page.textContent('#msgs')).includes('Prova senza rete') && (await page.textContent('#msgs')).includes('in coda'), 'il testo si aggiunge alla chat «in coda» (la scheda non e\' collegata)');
  await page.reload(); await page.waitForSelector('#list .it');
  check(await items().count() === 5, 'dopo il ricaricamento le chat ci sono ancora');
  await enter('#list .it >> nth=0');
  check((await page.textContent('#msgs')).includes('Prova senza rete'), 'e il testo scritto e\' ancora li\'');

  await page.fill('#txt', 'bozza non inviata'); await page.click('#back'); await page.waitForSelector('#s-list.on #list .it');
  await enter('#list .it >> nth=0');
  check(await page.inputValue('#txt') === 'bozza non inviata', 'la bozza si salva uscendo dalla chat e torna riaprendola');
  await page.fill('#txt', '');

  const mic = await page.locator('#mic').boundingBox(); const n0 = await page.locator('#msgs .b').count();
  await page.mouse.move(mic.x + mic.width / 2, mic.y + mic.height / 2); await page.mouse.down(); await page.waitForTimeout(1300);
  check(await page.isVisible('#rec') && /^0:0[1-2]$/.test(await page.textContent('#rec-t')) && /Codec2 1200: circa \d/.test(await page.textContent('#rec-est')), 'tenendo premuto il microfono: registrazione, tempo e stima dei byte (solo l\'aspetto)');
  await page.mouse.up();
  check(!(await page.isVisible('#rec')) && await page.locator('#msgs .b').count() === n0 && await page.isVisible('#toast'), 'rilasciando non si salva niente e l\'app lo dice');

  await page.click('#back'); await page.waitForSelector('#s-list.on #list .it');
  await enter('#list .it:has(b:text-is("IK5PWR"))');
  check((await page.textContent('#msgs')).includes('non consegnato') && (await page.textContent('#msgs')).includes('Riprova'), 'il vocale non consegnato ha «Riprova»');
  await page.click('#msgs .lnk:has-text("Riprova")'); await page.waitForTimeout(250);
  check((await page.textContent('#msgs')).includes('in coda') && !(await page.textContent('#msgs')).includes('Riprova'), 'Riprova rimette il messaggio in coda');
  await page.click('#back'); await page.waitForSelector('#s-list.on #list .it');

  await page.click('#newchat'); await page.fill('#modal input', 'x');  await page.click('#m-btns button:has-text("Apri")');
  check((await page.textContent('#m-body')).includes('Nominativo non valido'), 'un nominativo non valido e\' rifiutato');
  await page.fill('#modal input', 'ik1abc'); await page.click('#m-btns button:has-text("Apri")'); await page.waitForSelector('#s-chat.on'); await page.waitForTimeout(200);
  check(await page.isVisible('#s-chat') && (await page.textContent('#c-name')) === 'IK1ABC', 'nuova chat con un nominativo (in maiuscolo)');
  await page.click('#back'); await page.waitForSelector('#s-list.on #list .it');
  check(await items().count() === 5, 'una chat senza messaggi non compare nell\'elenco (' + await items().count() + ' chat)');

  // esportazione, cancellazione, importazione
  await page.click('#menu');
  const [dl] = await Promise.all([page.waitForEvent('download'), page.click('#modal .mi:has-text("Esporta")')]);
  const tmp = path.join(os.tmpdir(), 'vlchat-export-' + Date.now() + '.json'); await dl.saveAs(tmp);
  const exp = JSON.parse(fs.readFileSync(tmp, 'utf8'));
  check(exp.format === 'vl-chat-export-1' && exp.messages.length === 9 && /^volora-chat-\d{8}\.json$/.test(dl.suggestedFilename()), 'l\'esportazione e\' un file con 9 messaggi (' + dl.suggestedFilename() + ')');
  await openMenu('Cancella tutto'); await page.click('#m-btns button:has-text("Cancella tutto")');
  await page.waitForSelector('#list .empty');
  check(await items().count() === 0, 'cancella tutto: elenco vuoto');
  await page.setInputFiles('#imp', tmp); await page.waitForSelector('#list .it');
  check(await items().count() >= 5 && (await page.textContent('#mem')).includes('9 messaggi'), 'importando il file tornano le chat e i 9 messaggi');
  await page.setInputFiles('#imp', tmp); await page.waitForTimeout(500);
  check((await page.textContent('#mem')).includes('9 messaggi'), 'importare di nuovo lo stesso file non crea doppioni');
  fs.rmSync(tmp, { force: true });

  await enter('#list .it:has-text("IU5SEK/N")');
  await page.click('#cmenu'); await page.click('#modal .mi:has-text("Cancella questa chat")'); await page.click('#m-btns button:has-text("Cancella")');
  await page.waitForSelector('#s-list.on');
  check(!(await page.textContent('#list')).includes('IU5SEK/N'), 'si cancella una chat con la conferma');

  check(net.length === 0, 'NESSUNA richiesta di rete tentata' + (net.length ? ': ' + net.join(' | ') : ''));
  check(errs.length === 0, 'nessun errore nella pagina' + (errs.length ? ': ' + errs.join(' | ') : ''));
  await browser.close();
  console.log(fails ? 'FALLITE: ' + fails : 'VoLoRa Chat senza Internet: tutte le prove passate'); process.exit(fails ? 1 : 0);
})();
