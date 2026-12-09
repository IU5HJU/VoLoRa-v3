// Prova della pagina di configurazione USB della scheda (site/configura.html) con una scheda finta su Web Serial: collegamento, impostazioni iniziali (il nominativo riavvia la scheda e il nome Bluetooth
// cambia), codice Bluetooth fisso, passaggio alla Voce e verifica audio (stesso modulo audio-check.js del telefono).
//   node tests/page/run_scheda.js <cartella-del-sito>
const { chromium } = require('playwright');
const http = require('http');
const fs = require('fs');
const path = require('path');
const site = path.resolve(process.argv[2] || '_site');
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };
const TIPI = { '.html': 'text/html', '.js': 'text/javascript' };
// La scheda finta: gira nella pagina e parla come il firmware (firmware/v3/src/main_mobile.cpp): CFG, CALL con riavvio, LOC, FREQ, POWER, MODO, VMIC, BTCODICE, MICMIS, TONI, PROVACODEC.
const FAKE = () => {
  const enc = new TextEncoder(), dec = new TextDecoder();
  const b = window.__board = { cmds: [], call: '-', loc: '-', freq: '433.475', power: 17, mode: 0, vmic: -60, vvol: 5, code: '216894', micCalls: 0, rfIngress: false, boots: 0 };
  let ctrl;
  const out = t => ctrl.enqueue(enc.encode(t));
  const cfg = () => 'CFG call=' + b.call + ' freq=' + b.freq + ' power=' + b.power + ' pmin=2 pmax=17 mode=' + b.mode + ' gps=' + (b.gps || 0) + ' gpsok=' + (b.gpsok || 0) + ' loc=' + b.loc + ' beacon=0 tcxo=0 gap=0 vvol=' + b.vvol + ' vmic=' + b.vmic + ' chip=SX1278 fw=abc1234\n';
  const name = () => 'VoLoRa-V3' + (b.call === '-' ? '' : ' ' + b.call);
  const boot = () => { b.boots++; setTimeout(() => out('ets Jun  8 2016\nVoLoRa V3 mobile con radio vera (STUDIO) SX1278\nnome Bluetooth: ' + name() + '\nBLE acceso. Codice di accoppiamento: ' + b.code + '\n'), 30); };
  const handle = line => {
    b.cmds.push(line);
    const m = /^(\S+)\s*(.*)$/.exec(line.trim()) || [], c = (m[1] || '').toUpperCase(), a = m[2] || '';
    if (c === 'CFG') out(cfg());
    else if (c === 'CALL') { b.call = a.toUpperCase() + (a.toUpperCase().endsWith('/N') ? '' : ''); out('OK nominativo ' + b.call + '\nriavvio per annunciare il nome Bluetooth "' + name() + '"...\n'); boot(); }
    else if (c === 'LOC') { b.loc = a; out('OK posizione del nodo ' + a + ' (salvata)\n'); }
    else if (c === 'FREQ') { b.freq = a; out('OK frequenza ' + a + ' MHz\n'); }
    else if (c === 'POWER') { b.power = +a; out('potenza normale ' + a + ' dBm\n'); }
    else if (c === 'MODO') { b.mode = /VSTD/i.test(a) ? 1 : /VDIR/i.test(a) ? 2 : 0; out('[modo] passo al modo VOCE STD: riavvio\n'); boot(); }
    else if (c === 'GPS') { b.gps = /ON/i.test(a) ? 1 : 0; out('GPS ' + (b.gps ? 'acceso' : 'spento') + '\n'); }
    else if (c === 'VOL') { b.vvol = +a; out('OK volume ' + a + ' (salvato)\n'); }
    else if (c === 'VMIC') { b.vmic = +a; out('OK fondo del microfono ' + a + ' dB (salvato)\n'); }
    else if (c === 'BTCODICE') {
      if (/NUOVO/i.test(a)) { b.code = '987654'; out('OK nuovo codice di abbinamento 987654, abbinamenti cancellati: rimuovi la scheda dal Bluetooth del telefono e riabbinala. Riavvio...\n'); boot(); }
      else out('codice di abbinamento Bluetooth: ' + b.code + ' (fisso)\nCFG BT codice=' + b.code + ' nome=' + name() + '\n');
    }
    else if (c === 'MICMIS') {
      if (b.mode === 0) { out('ERR serve un modo Voce con l\'audio partito (MODO VSTD)\n'); return; }
      b.micCalls++; const s = b.micCalls % 2 === 1 ? 'fondo=-61 min=-63 max=-58' : 'fondo=-30 min=-45 max=-20';
      out('[mic] misuro il fondo per 3 s: stai in silenzio\n'); setTimeout(() => out('CFG MIC ' + s + ' frames=75\n'), 30);
    }
    else if (c === 'TONI') {
      let t = 'CFG AUDIO f=500 base=-80.0 tone=-40.0\nCFG AUDIO f=1000 base=-80.0 tone=-35.0\nCFG AUDIO f=2000 base=-80.0 tone=-50.0\nCFG AUDIO m1 rms=-60.0 agc=-70.0 dc=1.0\n';
      if (/RF/i.test(a)) t += b.rfIngress ? 'CFG AUDIO rf f=500 base=-60.0 tone=-40.0\nCFG AUDIO rf f=1000 base=-60.0 tone=-35.0\nCFG AUDIO rf f=2000 base=-60.0 tone=-50.0\nCFG AUDIO m2 rms=-40.0 agc=-50.0 dc=1.0\nCFG AUDIO rf pkts=20 len=120\n' : 'CFG AUDIO rf f=500 base=-80.0 tone=-40.0\nCFG AUDIO rf f=1000 base=-80.0 tone=-35.0\nCFG AUDIO rf f=2000 base=-80.0 tone=-50.0\nCFG AUDIO m2 rms=-60.0 agc=-70.0 dc=1.0\nCFG AUDIO rf pkts=20 len=120\n';
      out(t + 'CFG AUDIO fine\n');
    }
    else if (c === 'PROVACODEC') out('[codec] memoria libera prima 82804 byte (blocco massimo 60000), dopo l\'allocazione 34000\nCFG CODEC raw=-28.0 rawpeak=9000 dec=-30.0 decpeak=8000 encms=900 decms=600 frames=75\n[codec] memoria libera alla fine 82804 byte (prima 82804)\n');
    else out('OK ' + line + '\n');
  };
  let acc = '';
  const port = {
    open: async () => { boot(); },
    close: async () => {},
    readable: new ReadableStream({ start(c) { ctrl = c; } }),
    writable: new WritableStream({ write(v) { acc += dec.decode(v); let i; while ((i = acc.indexOf('\n')) >= 0) { const l = acc.slice(0, i); acc = acc.slice(i + 1); if (l.trim()) setTimeout(() => handle(l), 5); } } }),
  };
  Object.defineProperty(navigator, 'serial', { value: { requestPort: async () => port }, configurable: true });
};
(async () => {
  const server = http.createServer((req, res) => {
    const p = path.join(site, decodeURIComponent(req.url.split('?')[0]));
    if (!p.startsWith(site) || !fs.existsSync(p) || fs.statSync(p).isDirectory()) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': TIPI[path.extname(p)] || 'application/octet-stream' }); fs.createReadStream(p).pipe(res);
  }).listen(0);
  const port = server.address().port;
  const browser = await chromium.launch(process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {});
  for (const scheme of ['light', 'dark']) {
    const page = await (await browser.newContext({ viewport: { width: 700, height: 1000 }, colorScheme: scheme })).newPage();
    const errors = [];
    page.on('pageerror', e => errors.push(String(e)));
    await page.addInitScript(FAKE);
    await page.addInitScript(() => { window.__schedaFast = true; });
    await page.goto(`http://127.0.0.1:${port}/configura.html`);
    const wait = (fn, arg) => page.waitForFunction(fn, arg, { timeout: 8000 }).then(() => true, () => false);
    const txt = id => page.textContent('#' + id);
    check(await page.isHidden('#impost') && await page.isHidden('#btsec') && await page.isHidden('#audiosec'), `[${scheme}] prima del collegamento le impostazioni non si vedono`);
    await page.click('#connect');
    check(await wait(() => !document.getElementById('impost').hidden), `[${scheme}] collegata: compaiono le impostazioni`);
    check(!(await page.isHidden('#callwarn')), `[${scheme}] senza nominativo c'e' l'avviso (Bluetooth senza nome, niente trasmissione)`);
    check(/Scheda SX1278, firmware abc1234/.test(await txt('info')), `[${scheme}] la riga della scheda: chip e firmware`);
    check(await wait(() => document.getElementById('btcode').textContent === '216894'), `[${scheme}] il codice Bluetooth e' mostrato`);
    await page.fill('#call', 'iu5hju'); await page.click('#m_save');
    check(await wait(() => window.__board.cmds.includes('CALL IU5HJU')), `[${scheme}] nominativo: CALL IU5HJU (in maiuscolo)`);
    check(await wait(() => document.getElementById('callwarn').hidden && /nominativo IU5HJU/.test(document.getElementById('info').textContent)), `[${scheme}] dopo il riavvio la pagina rilegge le impostazioni: nominativo impostato, avviso sparito`);
    check(await wait(() => /VoLoRa-V3 IU5HJU/.test(document.getElementById('btname').textContent) && document.getElementById('btcode').textContent === '216894'), `[${scheme}] il nome Bluetooth ora porta il nominativo e il codice e' lo stesso di prima`);
    check(await page.evaluate(() => window.__board.boots) === 2, `[${scheme}] la scheda si e' riavviata una sola volta per il nominativo`);
    await page.fill('#loc', 'JN53ml'); await page.click('#m_save');
    check(await wait(() => window.__board.cmds.includes('LOC JN53ml')), `[${scheme}] locatore: LOC JN53ml`);
    await page.fill('#loc', 'xx'); await page.click('#m_save');
    check(/6 caratteri/.test(await txt('msg')), `[${scheme}] un locatore sbagliato non parte`);
    check(await page.isHidden('#m_gpsrow'), `[${scheme}] senza GPS (T3) la riga del GPS non compare`);
    await page.evaluate(() => { window.__board.gpsok = 1; return loadCfg(); });
    check(await wait(() => !document.getElementById('m_gpsrow').hidden), `[${scheme}] con il GPS (T-Beam) compare la riga del GPS`);
    await page.check('#m_gps'); await page.click('#m_save');
    check(await wait(() => window.__board.cmds.includes('GPS ON')) && await wait(() => document.getElementById('m_gps').checked), `[${scheme}] GPS acceso dal Salva (nessun riavvio)`);
    await page.evaluate(() => { window.__board.gpsok = 0; window.__board.gps = 0; return loadCfg(); });
    await page.fill('#loc', 'JN53ml'); await page.fill('#freq', '433,600'); await page.click('#m_save');
    check(await wait(() => window.__board.cmds.includes('FREQ 433.600')), `[${scheme}] frequenza (la virgola diventa punto)`);
    check(await wait(() => /Fatto: impostazioni salvate \(la scheda non si è riavviata\)/.test(document.getElementById('msg').textContent)), `[${scheme}] salvato senza riavvio (il nominativo non e' cambiato)`);
    await page.selectOption('#pow', '10'); await page.click('#m_save');
    check(await wait(() => window.__board.cmds.includes('POWER 10')), `[${scheme}] potenza: POWER 10`);
    // codice nuovo
    page.once('dialog', d => d.dismiss()); await page.click('#btnew');
    await page.waitForTimeout(150);
    check(!(await page.evaluate(() => window.__board.cmds)).includes('BTCODICE NUOVO'), `[${scheme}] codice nuovo rifiutato: niente cambia`);
    page.once('dialog', d => d.accept()); await page.click('#btnew');
    check(await wait(() => document.getElementById('btcode').textContent === '987654'), `[${scheme}] codice nuovo: la scheda ne crea un altro e la pagina lo mostra`);
    // audio: in modo Dati si deve passare alla Voce
    check(!(await page.isHidden('#tovoice')) && await page.isDisabled('#v_mic') && await page.isDisabled('#v_vol'), `[${scheme}] in modo Dati compare «Passa alla Voce standard» e il fondo e il volume sono spenti (servono i modi Voce)`);
    await page.click('#tovoice');
    check(await wait(() => window.__board.cmds.includes('MODO VSTD') && document.getElementById('tovoice').hidden), `[${scheme}] passaggio alla Voce standard: MODO VSTD, il pulsante sparisce`);
    check(await wait(() => !document.getElementById('v_mic').disabled) && await page.inputValue('#v_mic') === '-60' && await page.inputValue('#v_vol') === '5', `[${scheme}] in Voce il fondo del microfono (-60) e il volume (5) si vedono nei campi e si possono ritoccare`);
    await page.click('#v_micup');
    check(await wait(() => window.__board.cmds.includes('VMIC -59')) && await wait(() => /Fondo del microfono -59 dBFS: salvato/.test(document.getElementById('v_msg').textContent)), `[${scheme}] fondo con il «+»: VMIC -59, salvato e vale subito`);
    await page.click('#v_micdn'); await page.click('#v_micdn');
    check(await wait(() => window.__board.cmds.includes('VMIC -61')) && await wait(() => document.getElementById('v_mic').value === '-61'), `[${scheme}] fondo con il «-»: VMIC -61 e il campo lo rilegge`);
    await page.fill('#v_mic', '-90'); await page.press('#v_mic', 'Enter'); await page.evaluate(() => document.getElementById('v_mic').dispatchEvent(new Event('change')));
    check(await wait(() => /da -80 a -36/.test(document.getElementById('v_msg').textContent)) && !(await page.evaluate(() => window.__board.cmds)).includes('VMIC -90'), `[${scheme}] un fondo fuori da -80 a -36 non parte e il campo torna al valore vero`);
    await page.fill('#v_mic', '-55'); await page.evaluate(() => document.getElementById('v_mic').dispatchEvent(new Event('change')));
    check(await wait(() => window.__board.cmds.includes('VMIC -55')), `[${scheme}] fondo scritto a mano: VMIC -55`);
    await page.click('#v_volup');
    check(await wait(() => window.__board.cmds.includes('VOL 6')), `[${scheme}] volume con il «+»: VOL 6`);
    await page.click('#a_floor');
    check(await wait(() => window.__board.cmds.includes('MICMIS') && window.__board.cmds.includes('VMIC -61')), `[${scheme}] misura del fondo: MICMIS e VMIC -61`);
    check(await wait(() => /salvato \(VMIC -61\)/.test(document.getElementById('a_out').textContent)), `[${scheme}] il fondo misurato e' salvato`);
    await wait(() => !document.getElementById('a_mic').disabled);
    await page.evaluate(() => { window.__board.micCalls = 0; });
    await page.click('#a_mic');
    check(await wait(() => /Il microfono sente: la voce sta \+?31 dB/.test(document.getElementById('a_out').textContent)), `[${scheme}] prova del microfono: 31 dB di differenza`);
    await wait(() => !document.getElementById('a_tones').disabled);
    await page.click('#a_tones');
    check(await wait(() => /nessun rientro di RF/.test(document.getElementById('a_out').textContent)), `[${scheme}] toni: sentiti e nessun rientro di RF`);
    await wait(() => !document.getElementById('a_tones').disabled);
    await page.evaluate(() => { window.__board.rfIngress = true; });
    await page.click('#a_tones');
    check(await wait(() => /la radiofrequenza rientra nel microfono/.test(document.getElementById('a_out').textContent)), `[${scheme}] toni: con la RF che rientra la pagina lo dice`);
    await wait(() => !document.getElementById('a_codec').disabled);
    await page.click('#a_codec');
    check(await wait(() => /dopo Codec2 -30\.0 dBFS/.test(document.getElementById('a_out').textContent)), `[${scheme}] prova del Codec2: livelli e tempi`);
    await page.click('#disconnect');
    check(await page.isHidden('#impost') && await page.isHidden('#audiosec'), `[${scheme}] scollegata: le impostazioni spariscono`);
    check(errors.length === 0, `[${scheme}] nessun errore JS ${errors.join('|')}`);
    await page.context().close();
  }
  await browser.close(); server.close();
  console.log(fails ? fails + ' prove fallite' : 'pagina di configurazione della scheda: tutte le prove passate');
  process.exit(fails ? 1 : 0);
})();
