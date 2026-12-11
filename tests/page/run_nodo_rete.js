// Prova della pagina di configurazione del nodo sulla rete di casa (firmware/v3/web/nodo.html, servita dal nodo su http://<indirizzo>/) con un nodo finto che parla come main_nodo.cpp:
// GET /api/cfg (senza segreti) e POST /api/salva (valida, un solo riavvio, risposta {ok,riavvio,msg}).    node tests/page/run_nodo_rete.js
const { chromium } = require('playwright');
const http = require('http'), fs = require('fs'), path = require('path');
const root = path.resolve(__dirname, '../..');
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };
const nodo = { ntext: '', idint: 10, freq: 433.475, power: 17, pmin: 2, pmax: 17, call: '', loc: '', wssid: '', rhost: '', rport: 0, rid: 0, rkey: false, wpass: false, rep: false, ora10: true, ora10n: 3, nssid: 11, wifi: true, link: false, v3: false, chip: 'SX1278', fw: 'prova', ip: '192.168.1.50' };
const log = { salva: [], cfg: 0 };
let downUntil = 0;
const server = http.createServer((req, res) => {
  if (req.url === '/') { res.writeHead(200, { 'Content-Type': 'text/html' }); res.end(fs.readFileSync(path.join(root, 'firmware/v3/web/nodo.html'))); return; }
  if (Date.now() < downUntil) { req.socket.destroy(); return; }                       // il nodo si sta riavviando
  if (req.url === '/api/cfg') { log.cfg++; res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(nodo)); return; }
  if (req.url === '/api/identifica' && req.method === 'POST') { log.idnow = (log.idnow || 0) + 1; res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(nodo.loc ? { ok: true, msg: 'Identificativo in coda: parte appena il canale e\' libero.' } : { ok: false, msg: 'L\'identificativo dice anche la posizione: imposta prima il locatore del nodo.' })); return; }
  if (req.url === '/api/salva' && req.method === 'POST') {
    let b = ''; req.on('data', d => { b += d; }); req.on('end', () => {
      const f = Object.fromEntries(new URLSearchParams(b)); log.salva.push(f);
      const j = o => { res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(o)); };
      if (f.loc && !/^[A-Ra-r]{2}\d\d[A-Xa-x]{2}$/.test(f.loc)) return j({ ok: false, msg: 'Il locatore ha 6 caratteri, per esempio JN53kt.' });
      if (f.rep === '1' && !(f.call || nodo.call) ) return j({ ok: false, msg: 'Il ripetitore trasmette nominativo e posizione (sempre): imposta prima il nominativo e il locatore.' });
      let changed = false;
      if (f.ora10n !== undefined && f.ora10n !== '' && +f.ora10n !== nodo.ora10n) { nodo.ora10n = +f.ora10n; changed = true; }
      if (f.ora10 !== undefined && (f.ora10 === '1') !== nodo.ora10) { nodo.ora10 = f.ora10 === '1'; changed = true; }
      if (f.ntext !== undefined && f.ntext !== nodo.ntext) { nodo.ntext = f.ntext; changed = true; }
      if (f.idint && +f.idint !== nodo.idint) { nodo.idint = +f.idint; changed = true; }
      if (f.freq && Number(f.freq.replace(',', '.')) !== nodo.freq) { nodo.freq = Number(f.freq.replace(',', '.')); changed = true; }
      if (f.pow !== undefined && f.pow !== '' && +f.pow !== nodo.power) { nodo.power = +f.pow; changed = true; }
      if (f.call && f.call.toUpperCase() + '/N' !== nodo.call) { nodo.call = f.call.toUpperCase() + '/N'; changed = true; }
      if (f.loc && f.loc !== nodo.loc) { nodo.loc = f.loc; changed = true; }
      if (f.wssid && (f.wssid !== nodo.wssid || f.wpass)) { nodo.wssid = f.wssid; if (f.wpass) nodo.wpass = true; changed = true; }
      if (f.rhost && (f.rhost !== nodo.rhost || +f.rport !== nodo.rport || +f.rid !== nodo.rid || f.rkey)) { nodo.rhost = f.rhost; nodo.rport = +f.rport; nodo.rid = +f.rid; if (f.rkey) nodo.rkey = true; changed = true; }
      if ((f.rep === '1') !== nodo.rep) { nodo.rep = f.rep === '1'; changed = true; }
      if (!changed) return j({ ok: true, riavvio: false, msg: "Niente da salvare: le impostazioni sono gia' quelle del nodo." });
      j({ ok: true, riavvio: true, msg: 'Salvato.' }); downUntil = Date.now() + 1500; nodo.link = true;
    });
    return;
  }
  res.writeHead(404); res.end();
}).listen(0);
(async () => {
  const browser = await chromium.launch(process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {});
  const page = await (await browser.newContext({ viewport: { width: 420, height: 1000 } })).newPage();
  const errors = []; page.on('pageerror', e => errors.push(String(e)));
  await page.goto(`http://127.0.0.1:${server.address().port}/`);
  const wait = async (f, ms = 8000) => { const t0 = Date.now(); while (Date.now() - t0 < ms) { if (await page.evaluate(f)) return true; await page.waitForTimeout(40); } return false; };
  check(await wait(() => /NOMINATIVO NON IMPOSTATO/.test(document.getElementById('stato').textContent)), 'la pagina legge le impostazioni e dice che il nominativo non c\'e\'');
  check(await page.inputValue('#freq') === '433.475' && await page.inputValue('#pow') === '17' && (await page.$$eval('#pow option', o => o.length)) === 6, 'frequenza e potenza di adesso nei campi (potenze da 17 a 2 dBm)');
  check(await page.inputValue('#rhost') === 'iu5hju.ddns.net', 'reflector proposto di partenza (modificabile)');
  check(/Wi-Fi collegato \(192\.168\.1\.50\)/.test(await page.textContent('#stato')) && /reflector non configurato/.test(await page.textContent('#stato')), 'stato: Wi-Fi con l\'indirizzo, reflector non configurato');
  // errore dal nodo: il locatore
  await page.fill('#call', 'iu5hju'); await page.fill('#loc', 'XX'); await page.click('#save');
  check(await wait(() => /locatore ha 6 caratteri/.test(document.getElementById('st').textContent)) && await page.getAttribute('#st', 'class') === 'err', 'errore del nodo (locatore): si mostra e non si riavvia');
  check(await wait(() => !document.getElementById('save').disabled), 'il pulsante torna attivo');
  // tutto insieme
  await page.fill('#loc', 'JN53kt'); await page.fill('#wssid', 'IU5HJU_mobile'); await page.fill('#wpass', 'segreta123'); await page.fill('#rhost', 'iu5hju.ddns.net'); await page.fill('#rport', '5400'); await page.fill('#rid', '7'); await page.fill('#rkey', '000102030405060708090a0b0c0d0e0f'); await page.check('#rep'); await page.fill('#ntext', 'Nodo ARI Vinci'); await page.fill('#idint', '5'); await page.fill('#freq', '433,600'); await page.selectOption('#pow', '10');
  await page.click('#save');
  check(await wait(() => /Fatto: il nodo è ripartito/.test(document.getElementById('st').textContent), 20000), 'salva tutto: il nodo si riavvia (non risponde per un po\') e la pagina aspetta e rilegge');
  const s = log.salva[log.salva.length - 1];
  check(nodo.ntext === 'Nodo ARI Vinci' && nodo.idint === 5 && await page.inputValue('#ntext') === 'Nodo ARI Vinci' && nodo.freq === 433.6 && nodo.power === 10 && await page.inputValue('#freq') === '433.600' && await page.inputValue('#pow') === '10', 'frequenza e potenza salvate con lo stesso salvataggio e rilette');
  check(s.call === 'iu5hju' && s.loc === 'JN53kt' && s.rid === '7' && s.rep === '1' && s.wpass === 'segreta123', 'il modulo manda tutti i campi in una sola richiesta');
  check(log.salva.filter(x => x.loc === 'JN53kt').length === 1, 'una sola richiesta di salvataggio per tutto');
  check(s.ora10 === '1' && nodo.ora10 === true && await page.isChecked('#ora10'), 'il flag del BEACON a R10 e\' acceso di base e il modulo lo manda');
  await page.uncheck('#ora10'); await page.fill('#ora10n', '6'); await page.fill('#ntext', 'Nodo ARI Vinci 2'); await page.click('#save');
  check(await wait(() => /Fatto: il nodo è ripartito/.test(document.getElementById('st').textContent), 20000) && nodo.ora10 === false && !(await page.isChecked('#ora10')) && nodo.ora10n === 6 && await page.inputValue('#ora10n') === '6', 'spento dalla pagina (e la regola automatica a 6): il nodo li salva e la pagina li rilegge');
  check(await page.inputValue('#wpass') === '' && await page.inputValue('#rkey') === '' && await page.getAttribute('#wpass', 'placeholder') === 'salvata' && await page.getAttribute('#rkey', 'placeholder') === 'salvata', 'password e chiave non restano nei campi: «salvata»');
  check(/nominativo IU5HJU\/N/.test(await page.textContent('#stato')) && /ripetitore acceso/.test(await page.textContent('#stato')), 'lo stato mostra le nuove impostazioni');
  // niente da salvare: nessun riavvio
  await page.click('#save');
  check(await wait(() => /Niente da salvare/.test(document.getElementById('st').textContent)), 'senza modifiche: «niente da salvare» e nessun riavvio');
  await page.click('#idnow');
  check(await wait(() => /Identificativo in coda/.test(document.getElementById('idnowmsg').textContent)) && log.idnow === 1, 'pulsante «Trasmetti l\'identificativo adesso»: una richiesta al nodo e la sua risposta sulla pagina');
  check(errors.length === 0, 'nessun errore nella pagina ' + errors.join(' | '));
  await browser.close(); server.close();
  console.log(fails ? fails + ' FALLITE' : 'pagina di rete del nodo: tutte le prove passate');
  process.exit(fails ? 1 : 0);
})();
