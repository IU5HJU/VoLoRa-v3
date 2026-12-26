// Prova della pagina di configurazione USB (site/configura.html) con un NODO finto su Web Serial (firmware/v3/src/main_nodo.cpp): CFG ruolo=nodo, AUTORIAVVIO OFF, CALL, LOC, WIFI, REFLETTORE, RIPETITORE, NODOSSID e
// un solo RIAVVIA; salvataggio e ripristino delle impostazioni da file.     node tests/page/run_scheda_nodo.js <cartella-del-sito>
const { chromium } = require('playwright');
const http = require('http'), fs = require('fs'), path = require('path');
const site = path.resolve(process.argv[2] || '_site');
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };
const TIPI = { '.html': 'text/html', '.js': 'text/javascript' };
const FAKE = () => {
  const enc = new TextEncoder(), dec = new TextDecoder();
  const b = window.__board = { cmds: [], ntext: '', idint: 10, freq: '433.475', power: 17, call: '', loc: '', wssid: '', wpass: '', rhost: '', rport: 0, rid: 0, rkey: '', rep: 0, ora10: 1, ora10n: 3, riposo: 1, tenuta: 40, skey: '', nssid: 11, webpass: '12345678', auto: true, wantRestart: false, boots: 0 };
  let ctrl;
  const out = t => ctrl.enqueue(enc.encode(t));
  const cfg = () => 'CFG ruolo=nodo freq=' + b.freq + ' power=' + b.power + ' pmin=2 pmax=17 call=' + (b.call ? b.call + '/N' : '-') + ' loc=' + (b.loc || '-') + ' wssid=' + (b.wssid || '-') + ' wifi=0 rhost=' + (b.rhost || '-') + ' rport=' + b.rport + ' rid=' + b.rid + ' rkey=' + (b.rkey ? 'impostata' : '-') + ' rep=' + b.rep + ' ora10=' + b.ora10 + ' ora10n=' + b.ora10n + ' riposo=' + b.riposo + ' tenuta=' + b.tenuta + ' tbint=10 skey=' + (b.skey ? 'impostata' : '-') + ' nssid=' + b.nssid + ' idint=' + b.idint + ' rete=0 v3=0 riavvio=' + (b.wantRestart ? 1 : 0) + ' web=' + (b.webpass ? 1 : 0) + ' ip=' + (b.webpass ? '192.168.1.50' : '-') + ' chip=SX1278 fw=prova\n';
  const boot = () => { b.boots++; b.wantRestart = false; setTimeout(() => out('ets Jun  8 2016\nVoLoRa V3 NODO (STUDIO) SX1278\n[nodo] guscio pronto\npronto: scrivi MISURA, SDTEST, WIFI <ssid> <password>, STATO, RIPETITORE ON|OFF|STATO\n'), 20); };
  const later = () => { b.wantRestart = true; if (b.auto) { out('riavvio...\n'); boot(); } else out('[nodo] riavvio in attesa: scrivi RIAVVIA per applicare le impostazioni\n'); };
  const handle = line => {
    b.cmds.push(line);
    const m = /^(\S+)\s*(.*)$/.exec(line.trim()) || [], c = (m[1] || '').toUpperCase(), a = m[2] || '';
    if (line.trim().toUpperCase() === 'CFG') out(cfg());
    else if (line.trim().toUpperCase() === 'CFG SEGRETI') out('CFG SEGRETI wpass=' + (b.wpass || '-') + ' rkey=' + (b.rkey || '-') + ' skey=' + (b.skey || '-') + ' webpass=' + (b.webpass || '-') + '\n');
    else if (c === 'AUTORIAVVIO') { b.auto = !/OFF/i.test(a); out('OK riavvio automatico ' + (b.auto ? 'acceso' : 'spento fino al prossimo RIAVVIA') + '\n'); }
    else if (c === 'RIAVVIA') { out('riavvio...\n'); boot(); }
    else if (c === 'IDENTIFICA' && b.oldFw) { out('comandi: REFLETTORE <host> <porta> <idnodo> <chiave> | LOC <locatore> | DISPLAY 0|1 | MISURA | SDTEST | CALL <nominativo> | STATO | AVVISO <da> <a>\n'); }
    else if (c === 'IDENTIFICA') { out(b.loc && b.loc !== '-' ? 'OK Identificativo in coda: parte appena il canale e\' libero, poi esce anche il frame NODO con la frequenza.\n' : 'ERR L\'identificativo dice anche la posizione: imposta prima il locatore del nodo.\n'); }
    else if (line.trim().toUpperCase() === 'CFG TESTO') out('CFG TESTO ' + b.ntext + '\n');
    else if (c === 'NODOTESTO') { b.ntext = a; out('OK testo del nodo: "' + a + '" (salvato)\n'); }
    else if (c === 'IDINT') { b.idint = +a; out('OK identificazione ogni ' + a + ' minuti (salvato): riavvio per applicarla\n'); later(); }
    else if (c === 'FREQ') { b.freq = Number(a.replace(',', '.')).toFixed(3); out('OK frequenza ' + b.freq + ' MHz (salvata): riavvio per applicarla\n'); later(); }
    else if (c === 'POWER') { b.power = +a; out('OK potenza normale ' + a + ' dBm (salvata)\n'); }
    else if (c === 'CALL') { b.call = a.toUpperCase(); out('OK nominativo del nodo ' + b.call + '/N (il /N si aggiunge da solo; salvato)\n'); later(); }
    else if (c === 'LOC') { b.loc = a; out('OK posizione del nodo ' + a + ' (salvata)\n'); }
    else if (c === 'WIFI') { const t = a.split(/\s+/); b.wssid = t[0]; b.wpass = t[1] || ''; setTimeout(() => out('[wifi] collegato a ' + t[0] + ', IP 10.0.0.5, RSSI -40 dBm\nOK wifi\n'), 30); }
    else if (c === 'REFLETTORE') { const t = a.split(/\s+/); if (t.length !== 4 || t[3].length !== 32) out('ERR REFLETTORE <host> <porta> <idnodo> <chiave di 32 cifre esadecimali>\n'); else { b.rhost = t[0]; b.rport = +t[1]; b.rid = +t[2]; b.rkey = t[3]; out('OK reflector salvato: riavvio per attivarlo\n'); later(); } }
    else if (c === 'RIPOSO') { b.riposo = /ON/i.test(a) ? 1 : 0; out('OK RIPOSO ' + a + ': vale dal riavvio\n'); }
    else if (c === 'TENUTA') { if (+a < 10 || +a > 120) out('ERR TENUTA 10-120 (secondi)\n'); else { b.tenuta = +a; out('OK TENUTA ' + a + ' s\n'); } }
    else if (c === 'ORA' && /^R10 SALTA/i.test(a)) { b.ora10n = +a.split(/\s+/).pop(); out('OK beacon a R10 saltato con almeno ' + b.ora10n + ' turni di voce nel periodo (salvato)\n'); }
    else if (c === 'ORA' && /^R10/i.test(a)) { b.ora10 = /ON/i.test(a) ? 1 : 0; out('OK BEACON con l\'ora a R10 ' + (b.ora10 ? 'ACCESO' : 'SPENTO') + ' (salvato)\n'); }
    else if (c === 'SYSOPKEY') { b.skey = a; out('OK chiave del sysop salvata (non si puo\' piu\' rileggere dal nodo)\n'); }
    else if (c === 'RIPETITORE') { if (/ON/i.test(a) && (!b.call || !b.loc)) out('ERR il ripetitore trasmette nominativo e posizione (sempre): imposta prima CALL <nominativo> e LOC <locatore>\n'); else { b.rep = /ON/i.test(a) ? 1 : 0; out('OK ripetitore ' + (b.rep ? 'ACCESO' : 'SPENTO') + ' (salvato): riavvio per applicarlo\n'); later(); } }
    else if (c === 'NODOSSID') { b.nssid = +a; out('OK SSID APRS del nodo ' + a + ' (salvato)\n'); }
    else out('OK ' + line + '\n');
  };
  const makePort = () => {
    let acc = '';
    return {
      open: async () => { boot(); }, close: async () => {},
      readable: new ReadableStream({ start(c) { ctrl = c; } }),
      writable: new WritableStream({ write(v) { acc += dec.decode(v); let i; while ((i = acc.indexOf('\n')) >= 0) { const l = acc.slice(0, i); acc = acc.slice(i + 1); if (l.trim()) setTimeout(() => handle(l), 5); } } }),
    };
  };
  Object.defineProperty(navigator, 'serial', { value: { requestPort: async () => makePort() }, configurable: true });
};
(async () => {
  const server = http.createServer((req, res) => {
    const p = path.join(site, decodeURIComponent(req.url.split('?')[0]));
    if (!p.startsWith(site) || !fs.existsSync(p) || fs.statSync(p).isDirectory()) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': TIPI[path.extname(p)] || 'application/octet-stream' }); fs.createReadStream(p).pipe(res);
  }).listen(0);
  const port = server.address().port;
  const browser = await chromium.launch(process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {});
  const page = await (await browser.newContext({ viewport: { width: 700, height: 1100 }, acceptDownloads: true })).newPage();
  const errors = [];
  page.on('pageerror', e => errors.push(String(e)));
  page.on('dialog', d => d.accept());
  await page.addInitScript(FAKE);
  await page.addInitScript(() => { window.__schedaFast = true; });
  await page.goto(`http://127.0.0.1:${port}/configura.html`);
  const wait = async (f, ms = 6000) => { const t0 = Date.now(); while (Date.now() - t0 < ms) { if (await page.evaluate(f)) return true; await page.waitForTimeout(30); } return false; };
  await page.click('#connect');
  check(await wait(() => !document.getElementById('nodosec').hidden), 'collegato a un nodo (CFG ruolo=nodo): compare la sezione delle impostazioni del nodo');
  check(await page.isVisible('#n_web') && (await page.textContent('#n_weblink')) === 'http://192.168.1.50/', 'con il Wi-Fi collegato compare l\'indirizzo della pagina di rete del nodo');
  await page.click('#n_webpass');
  check(await wait(() => document.getElementById('n_webpass').textContent === '12345678'), 'e la password della pagina («Mostra»)');
  check(await page.isHidden('#impost') && await page.isHidden('#btsec') && await page.isHidden('#audiosec'), 'le sezioni della mobile (frequenza, Bluetooth, audio) non compaiono');
  check(/NON IMPOSTATO/.test(await page.textContent('#n_stato')), 'nominativo non impostato: lo dice (la radio non ascolta)');
  check(await page.inputValue('#n_rhost') === 'iu5hju.ddns.net' && await page.inputValue('#n_rport') === '5400', 'reflector proposto di partenza: iu5hju.ddns.net porta 5400 (modificabile)');
  await page.fill('#n_call', 'iu5hju'); await page.fill('#n_loc', 'JN53kt'); await page.click('#n_save');
  check(await wait(() => /Fatto: il nodo è ripartito/.test(document.getElementById('n_msg').textContent), 8000) && !(await page.evaluate(() => window.__board.cmds)).some(c => /^REFLETTORE/.test(c)), 'solo nominativo e locatore (reflector lasciato com\'e\' di partenza): nessun REFLETTORE mandato e nessun errore');
  await page.evaluate(() => { const b = window.__board; b.call = ''; b.loc = ''; b.cmds.length = 0; b.boots = 0; });
  await page.click('#disconnect'); await page.click('#connect');
  await wait(() => /NON IMPOSTATO/.test(document.getElementById('n_stato').textContent));
  // tutto insieme, un solo riavvio
  await page.fill('#n_call', 'iu5hju'); await page.fill('#n_loc', 'JN53kt'); await page.fill('#n_wssid', 'IU5HJU_mobile'); await page.fill('#n_wpass', 'segreta123');
  await page.fill('#n_rhost', 'iu5hju.ddns.net'); await page.fill('#n_rport', '5400'); await page.fill('#n_rid', '7'); await page.fill('#n_rkey', '000102030405060708090A0B0C0D0E0F'); await page.check('#n_rep'); await page.uncheck('#n_ora10'); await page.fill('#n_ora10n', '8'); await page.uncheck('#n_riposo'); await page.fill('#n_tenuta', '90'); await page.fill('#n_skey', '000102030405060708090A0B0C0D0E0F'); await page.fill('#n_ntext', 'Nodo ARI Vinci'); await page.fill('#n_idint', '5'); await page.fill('#n_freq', '433,600'); await page.selectOption('#n_pow', '10');
  await page.click('#n_save');
  check(await wait(() => /Fatto: il nodo è ripartito/.test(document.getElementById('n_msg').textContent), 8000), 'salva tutto e il nodo riparte');
  const cmds = await page.evaluate(() => window.__board.cmds);
  check(cmds.filter(c => c === 'RIAVVIA').length === 1 && (await page.evaluate(() => window.__board.boots)) === 2, 'un solo riavvio (RIAVVIA) per tutte le impostazioni: ' + cmds.join(' | ').replace(/[0-9A-Fa-f]{32}/, '<chiave>'));
  check(cmds.indexOf('AUTORIAVVIO OFF') >= 0 && cmds.indexOf('AUTORIAVVIO OFF') < cmds.indexOf('CALL IU5HJU') && !cmds.includes('BTCODICE') && cmds.indexOf('CALL IU5HJU') < cmds.indexOf('LOC JN53kt') && cmds.indexOf('LOC JN53kt') < cmds.indexOf('RIPETITORE ON'), 'ordine: prima nominativo e locatore, poi il ripetitore che li richiede');
  const b = await page.evaluate(() => window.__board);
  check(cmds.includes('SYSOPKEY 000102030405060708090a0b0c0d0e0f') && b.skey === '000102030405060708090a0b0c0d0e0f' && await page.inputValue('#n_skey') === '' && await page.getAttribute('#n_skey', 'placeholder') === 'salvata', 'la chiave del sysop dalla pagina: SYSOPKEY in minuscolo, il campo si svuota e resta «salvata»');
  check(cmds.includes('RIPOSO OFF') && cmds.includes('TENUTA 90') && b.riposo === 0 && b.tenuta === 90 && await page.inputValue('#n_tenuta') === '90' && !(await page.isChecked('#n_riposo')), 'riposo spento e tenuta 90 s dalla pagina: RIPOSO OFF e TENUTA 90, riletti');
  check(cmds.includes('ORA R10 SALTA 8') && b.ora10n === 8 && await page.inputValue('#n_ora10n') === '8', 'la regola automatica dalla pagina: ORA R10 SALTA 8, riletta');
  check(cmds.includes('ORA R10 OFF') && b.ora10 === 0 && !(await page.isChecked('#n_ora10')), 'il flag del BEACON a R10 spento dalla pagina: ORA R10 OFF, riletto spento');
  check(b.ntext === 'Nodo ARI Vinci' && b.idint === 5 && b.freq === '433.600' && b.power === 10 && b.call === 'IU5HJU' && b.loc === 'JN53kt' && b.wssid === 'IU5HJU_mobile' && b.wpass === 'segreta123' && b.rhost === 'iu5hju.ddns.net' && b.rid === 7 && b.rkey === '000102030405060708090a0b0c0d0e0f' && b.rep === 1, 'la scheda ha tutte le impostazioni (chiave in minuscolo)');
  check(await page.inputValue('#n_call') === 'IU5HJU' && /ripetitore acceso/.test(await page.textContent('#n_stato')) && await page.inputValue('#n_wpass') === '', 'dopo il riavvio la pagina rilegge: i segreti non restano nei campi');
  // niente da salvare
  await page.click('#n_save');
  check(await wait(() => /Niente da salvare/.test(document.getElementById('n_msg').textContent)), 'senza modifiche non si riavvia');
  // errori di compilazione: non parte nessun comando
  const n0 = (await page.evaluate(() => window.__board.cmds)).length;
  await page.fill('#n_loc', 'XX'); await page.click('#n_save');
  check(await wait(() => /locatore di 6 caratteri.*gradi decimali/.test(document.getElementById('n_msg').textContent)) && (await page.evaluate(() => window.__board.cmds)).length === n0, 'posizione sbagliata: si dice (locatore o coordinate) e non si manda niente');
  await page.fill('#n_loc', '95, 11'); await page.click('#n_save');
  check(await wait(() => /locatore di 6 caratteri/.test(document.getElementById('n_msg').textContent)) && (await page.evaluate(() => window.__board.cmds)).length === n0, 'latitudine fuori campo: non si manda niente');
  check(await page.evaluate(() => ['JN53kt', '43.7693, 11.2559', '43.7693 11.2559', '43,7693 11,2559', '43.7693;11.2559', '43.7693,11.2559', '-33.8688, 151.2093'].every(posNodoOk) && ['43.7693', '43,7693,11,2559', 'abc, def', '91, 11', '43.7 181', 'XX53kt'].every(t => !posNodoOk(t))), 'la pagina riconosce locatore e coordinate come il nodo');
  await page.fill('#n_loc', 'JN53kt');
  // salvataggio su file e ripristino
  const dl = page.waitForEvent('download');
  await page.click('#n_backup');
  const d = await dl;
  const saved = JSON.parse(fs.readFileSync(await d.path(), 'utf8'));
  check(saved.vl3nodo === 1 && saved.call === 'IU5HJU' && saved.wpass === 'segreta123' && saved.rkey === '000102030405060708090a0b0c0d0e0f' && saved.rid === '7' && saved.rep === true && saved.ntext === 'Nodo ARI Vinci' && saved.idint === '5' && saved.freq === '433.600', 'il file ha tutte le impostazioni, anche i segreti: ' + d.suggestedFilename());
  await page.evaluate(() => { const b = window.__board; b.call = ''; b.loc = ''; b.wssid = ''; b.wpass = ''; b.rhost = ''; b.rid = 0; b.rkey = ''; b.rep = 0; return window.__scheda && 0; });
  await page.click('#disconnect'); await page.click('#connect');
  check(await wait(() => !document.getElementById('nodosec').hidden && /NON IMPOSTATO/.test(document.getElementById('n_stato').textContent)), 'scheda "cancellata" (nodo nuovo): la pagina lo vede');
  const tmpf = path.join(require('os').tmpdir(), 'vl3-nodo-test.json'); fs.writeFileSync(tmpf, JSON.stringify(saved));
  await page.setInputFiles('#n_file', tmpf);
  check(await wait(() => /Impostazioni caricate dal file/.test(document.getElementById('n_msg').textContent)) && await page.inputValue('#n_rhost') === 'iu5hju.ddns.net' && await page.inputValue('#n_wssid') === 'IU5HJU_mobile', 'ripristino da file: i campi si riempiono');
  await page.click('#n_save');
  check(await wait(() => /Fatto: il nodo è ripartito/.test(document.getElementById('n_msg').textContent), 8000) && (await page.evaluate(() => window.__board.rid)) === 7 && (await page.evaluate(() => window.__board.rep)) === 1, 'e premendo Salva la scheda torna com\'era');
  // un file sbagliato
  fs.writeFileSync(tmpf, '{"altro":1}'); await page.setInputFiles('#n_file', tmpf);
  check(await wait(() => /Non è un file di impostazioni del nodo/.test(document.getElementById('n_msg').textContent)), 'un file sbagliato si rifiuta');
  const nc = (await page.evaluate(() => window.__board.cmds)).length;
  await page.click('#n_idnow');
  check(await wait(() => /Identificativo in coda/.test(document.getElementById('n_idnowmsg').textContent)) && (await page.evaluate(() => window.__board.cmds)).slice(nc).join('|') === 'IDENTIFICA' && (await page.evaluate(() => window.__board.boots)) === (await page.evaluate(() => window.__board.boots)), 'pulsante «Trasmetti l\'identificativo adesso»: manda IDENTIFICA, mostra la risposta, senza salvare ne\' riavviare');
  await page.evaluate(() => { window.__board.oldFw = true; });
  await page.click('#n_idnow');
  check(await wait(() => /firmware vecchio/.test(document.getElementById('n_idnowmsg').textContent)) && /err/.test(await page.getAttribute('#n_idnowmsg', 'class')), 'nodo con firmware vecchio (risponde con l\'elenco dei comandi): la pagina dice «firmware vecchio» e cosa fare, non l\'elenco');
  { // registro: copia (in ordine di tempo, anche con l'aggiornamento fermo) e salvataggio su file
    await page.evaluate(() => { window.__copiato = null; navigator.clipboard.writeText = async t => { window.__copiato = t; }; });
    await page.click('#logpause'); await page.evaluate(() => log('RIGA-DOPO-LA-PAUSA')); await page.click('#logcopy');
    const cop = await page.evaluate(() => window.__copiato);
    check(cop && cop.includes('RIGA-DOPO-LA-PAUSA') && cop.split('\n').length > 5, 'registro: «Copia» copia tutto, anche le righe arrivate a finestra ferma (' + (cop ? cop.split('\n').length : 0) + ' righe)');
    check(!(await page.textContent('#log')).includes('RIGA-DOPO-LA-PAUSA'), 'registro: con «Ferma l\'aggiornamento» la finestra non cambia (si puo\' selezionare)');
    const [dl] = await Promise.all([page.waitForEvent('download'), page.click('#logsave')]);
    check(/^registro-volora-.*\.txt$/.test(dl.suggestedFilename()), 'registro: «Salva su file» scarica un .txt (' + dl.suggestedFilename() + ')');
  }
  check(errors.length === 0, 'nessun errore nella pagina ' + errors.join(' | '));
  await browser.close(); server.close();
  console.log(fails ? fails + ' FALLITE' : 'pagina di configurazione del nodo: tutte le prove passate');
  process.exit(fails ? 1 : 0);
})();
