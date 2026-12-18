// Prova della pagina di configurazione del nodo sulla rete di casa (firmware/v3/web/nodo.html, servita dal nodo su http://<indirizzo>/) con un nodo finto che parla come main_nodo.cpp:
// GET /api/cfg (senza segreti) e POST /api/salva (valida, un solo riavvio, risposta {ok,riavvio,msg}).    node tests/page/run_nodo_rete.js
const { chromium } = require('playwright');
const http = require('http'), fs = require('fs'), path = require('path');
const root = path.resolve(__dirname, '../..');
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };
const nodo = { ntext: '', idint: 10, freq: 433.475, power: 17, pmin: 2, pmax: 17, call: '', loc: '', wssid: '', rhost: '', rport: 0, rid: 0, rkey: false, wpass: false, rep: false, ora10: true, riposo: true, tenuta: 40, ora10n: 3, skey: false, nssid: 11, wifi: true, link: false, v3: false, chip: 'SX1278', fw: 'prova', ip: '192.168.1.50' };
const log = { salva: [], cfg: 0 };
// il nodo finto dell'OTA: tiene i pezzi, verifica quando richiesto (a modo suo: busta che comincia per VL3F e firma «buona» se il byte 70 e' 1), applica
const ota = { build: 120, tag: 'b7ff633', sd: true, area: true, url: 'https://iu5hju.github.io/VoLoRa-v3/firmware-v3/nodo_t3/', disponibile: 0, cerco: 0, scarico: 0, valida: false, versione: 0, applico: false, pct: 0, prova: 0, msg: '', applied: 0, cleared: 0, searches: 0, downloads: 0, wifi: true, saved: [] };
const otaJson = () => JSON.stringify({ build: ota.build, tag: ota.tag, sd: ota.sd, area: ota.area, url: ota.url, disponibile: ota.disponibile, ricevuti: ota.scarico > 0 ? 40 - 10 * ota.scarico : 0, pezzi: ota.scarico > 0 ? 40 : 0, valida: ota.valida, versione: ota.versione, cerco: ota.cerco > 0, scarico: ota.scarico > 0, applico: ota.applico, pct: ota.pct, prova: ota.prova, avvii: 1, nuova: ota.versione, cattiva: 0, msg: ota.msg });
const sdPng = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==', 'base64'), sdTxt = Buffer.from('Sono arrivato in vetta, qui IZ5FSN');
const deliv = { req: [], state: 'nessuna', polls: 0, mode: 'ok' };
const sdUp = [], sdLog = { file: [], up: [], togli: [], any: 0, elimina: [], elenco: 0 }; let sdFull = false;
const sdObjs = [{ id: 1, dim: sdPng.length, mime: 'image/png', ext: 'png', da: 'IZ5FSN', a: 'IK5XYZ', tipo: 2 }, { id: 2, dim: sdTxt.length, mime: 'text/plain; charset=utf-8', ext: 'txt', da: 'IZ5FSN', a: 'IU5HJU/N', tipo: 0 }, { id: 3, dim: 40, mime: 'application/octet-stream', ext: 'bin', da: '', a: '', tipo: -1 }];
let dropBusyOnce = true, dropPending = 0;
let downUntil = 0;
const server = http.createServer((req, res) => {
  if (req.url === '/') { res.writeHead(200, { 'Content-Type': 'text/html' }); res.end(fs.readFileSync(path.join(root, 'firmware/v3/web/nodo.html'))); return; }
  if (req.url === '/archivio') { res.writeHead(200, { 'Content-Type': 'text/html' }); res.end(fs.readFileSync(path.join(root, 'firmware/v3/web/archivio.html'))); return; }
  if (req.url.startsWith('/api/sd')) sdLog.any++;
  if (Date.now() < downUntil) { req.socket.destroy(); return; }                       // il nodo si sta riavviando
  if (req.url === '/api/cfg') { log.cfg++; res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(nodo)); return; }
  if (req.url === '/api/identifica' && req.method === 'POST') { log.idnow = (log.idnow || 0) + 1; res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(nodo.loc ? { ok: true, msg: 'Identificativo in coda: parte appena il canale e\' libero.' } : { ok: false, msg: 'L\'identificativo dice anche la posizione: imposta prima il locatore del nodo.' })); return; }
  const jj = (o) => { res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(o)); };
  if (req.url === '/api/ota' && req.method === 'GET') {
    if (ota.cerco > 0 && --ota.cerco === 0) { ota.disponibile = 130; ota.msg = 'Disponibile la versione 130 (installata 120).'; }
    if (ota.scarico > 0 && --ota.scarico === 0) { ota.valida = true; ota.versione = 130; ota.msg = 'Firmware 130 scaricato e verificato.'; ota.applico = true; setTimeout(() => { ota.applico = false; ota.prova = 1; downUntil = Date.now() + 1500; ota.msg = ''; }, 900); }
    res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(otaJson()); return;
  }
  if (req.url === '/api/ota/indirizzo' && req.method === 'POST') {
    let b = ''; req.on('data', d => { b += d; }); req.on('end', () => { const u = new URLSearchParams(b).get('url'); ota.saved.push(u);
      if (u && !/^https?:\/\//.test(u)) return jj({ ok: false, msg: 'Indirizzo non valido: deve cominciare con https:// o http://' });
      ota.url = u || 'https://iu5hju.github.io/VoLoRa-v3/firmware-v3/nodo_t3/'; jj({ ok: true, msg: 'Indirizzo salvato.' }); }); return;
  }
  if (req.url === '/api/ota/cerca' && req.method === 'POST') { ota.searches++; if (!ota.wifi) { ota.msg = 'Manca il Wi-Fi: l\'aggiornamento si fa solo da Wi-Fi.'; return jj({ ok: false, msg: ota.msg }); } ota.msg = 'Riavvio per cercare'; jj({ ok: true, msg: ota.msg }); setTimeout(() => { downUntil = Date.now() + 4000; ota.disponibile = 130; ota.msg = 'Disponibile la versione 130 (installata 120).'; }, 300); return; }
  if (req.url === '/api/ota/scarica' && req.method === 'POST') { ota.downloads++; ota.msg = 'Riavvio in modalita\' aggiornamento'; jj({ ok: true, msg: ota.msg }); setTimeout(() => { downUntil = Date.now() + 5000; ota.prova = 1; ota.versione = 130; ota.msg = 'Installato: il nodo si riavvia nel firmware 130 (in prova).'; }, 300); return; }
  if (req.url === '/api/ota/annulla' && req.method === 'POST') { ota.cleared++; ota.scarico = 0; ota.valida = false; ota.msg = ''; return jj({ ok: true, msg: 'Annullato: appoggio svuotato.' }); }
  // la SD finta (archivio del nodo): una foto, un testo, un file qualunque e i file caricati dalla pagina
  // il server vero (ESPAsyncWebServer) fa rispondere /api/sd anche a /api/sd/file: l'elenco sta su /api/sd/elenco e un /api/sd senza altro non esiste
  if (req.url === '/api/sd' && req.method === 'GET') { res.writeHead(200, { 'Content-Type': 'application/json' }); res.end('{"sbagliato":true}'); return; }
  if (req.url === '/api/sd/elenco' && req.method === 'GET') { sdLog.elenco++; res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify({ sd: true, nodo: 'IU5HJU/N', totale: 7766000000, troncato: false,
    oggetti: sdObjs, caricati: sdUp.map(f => ({ nome: f.nome, dim: f.dati.length, mime: f.mime, ext: f.nome.split('.').pop() })),
    usati: sdObjs.reduce((n, o) => n + o.dim, 0) + sdUp.reduce((n, f) => n + f.dati.length, 0) })); return; }
  if (req.url.startsWith('/api/sd/elimina') && req.method === 'POST') { const id = +new URL(req.url, 'http://x').searchParams.get('o'); sdLog.elimina.push(id); dropPending = 2; res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify({ ok: true, msg: 'In coda.' })); return; }
  if (req.url === '/api/sd/elimina' && req.method === 'GET') {
    const wait = dropPending > 0 ? (--dropPending, true) : false; let esito = 0;
    if (!wait && sdLog.elimina.length) { const id = sdLog.elimina[sdLog.elimina.length - 1]; if (id === 2 && dropBusyOnce) { dropBusyOnce = false; esito = 2; } else { const i = sdObjs.findIndex(o => o.id === id); if (i >= 0) sdObjs.splice(i, 1); esito = 1; } }
    res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify({ attesa: wait, esito })); return; }
  if (req.url.startsWith('/api/sd/file') && req.method === 'GET') {
    const u = new URL(req.url, 'http://x'); sdLog.file.push(req.url);
    let body, mime; if (u.searchParams.get('o') === '1') { body = sdPng; mime = 'image/png'; } else if (u.searchParams.get('o') === '2') { body = sdTxt; mime = 'text/plain; charset=utf-8'; } else if (u.searchParams.get('o') === '3') { body = Buffer.alloc(40, 7); mime = 'application/octet-stream'; }
    else { const f = sdUp.find(x => x.nome === u.searchParams.get('c')); if (f) { body = f.dati; mime = f.mime; } }
    if (!body) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': mime, 'Content-Disposition': (u.searchParams.has('scarica') ? 'attachment' : 'inline') + '; filename="x"' }); res.end(body); return; }
  if (req.url === '/api/sd/carica' && req.method === 'POST') {
    const chunks = []; req.on('data', d => chunks.push(d)); req.on('end', () => {
      const b = Buffer.concat(chunks), txt = b.toString('latin1'), m = /filename="([^"]*)"/.exec(txt), name = m ? m[1] : '';
      const start = b.indexOf('\r\n\r\n') + 4, end = b.lastIndexOf('\r\n--'); sdLog.up.push({ name, bytes: end - start });
      if (sdFull) { res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify({ ok: false, salvati: 0, scartati: 1, msg: 'spazio sulla SD insufficiente' })); return; }
      sdUp.push({ nome: name.replace(/[^A-Za-z0-9._-]/g, '_'), dati: b.subarray(start, end), mime: /\.png$/i.test(name) ? 'image/png' : 'text/plain; charset=utf-8' });
      res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify({ ok: true, salvati: 1, scartati: 0, msg: '' }));
    }); return; }
  if (req.url.startsWith('/api/sd/consegna') && req.method === 'POST') { deliv.req.push(new URL(req.url, 'http://x').searchParams.get('o')); deliv.state = 'inCorso'; deliv.polls = 0; res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify({ ok: true, msg: 'In coda.' })); return; }
  if (req.url === '/api/sd/consegna' && req.method === 'GET') { if (deliv.state === 'inCorso' && ++deliv.polls >= 4) deliv.state = deliv.mode === 'ok' ? 'consegnato' : 'nessunaRisposta'; res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify({ stato: deliv.state, fase: deliv.state === 'inCorso' ? (deliv.polls <= 1 ? 'R5' : 'R10') : (deliv.mode === 'ok' ? 'invio' : 'R10'), a: 'IK5XYZ', msg: '' })); return; }
  if (req.url.startsWith('/api/sd/togli') && req.method === 'POST') { const n = new URL(req.url, 'http://x').searchParams.get('c'); const i = sdUp.findIndex(x => x.nome === n); if (i >= 0) sdUp.splice(i, 1); sdLog.togli.push(n); res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify({ ok: i >= 0 })); return; }
  if (req.url === '/api/salva' && req.method === 'POST') {
    let b = ''; req.on('data', d => { b += d; }); req.on('end', () => {
      const f = Object.fromEntries(new URLSearchParams(b)); log.salva.push(f);
      const j = o => { res.writeHead(200, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(o)); };
      if (f.loc && !/^[A-Ra-r]{2}\d\d[A-Xa-x]{2}$/.test(f.loc)) return j({ ok: false, msg: 'Il locatore ha 6 caratteri, per esempio JN53kt.' });
      if (f.rep === '1' && !(f.call || nodo.call) ) return j({ ok: false, msg: 'Il ripetitore trasmette nominativo e posizione (sempre): imposta prima il nominativo e il locatore.' });
      let changed = false;
      if (f.skey) { nodo.skey = true; changed = true; }
      if (f.ora10n !== undefined && f.ora10n !== '' && +f.ora10n !== nodo.ora10n) { nodo.ora10n = +f.ora10n; changed = true; }
      if (f.tenuta && (+f.tenuta < 10 || +f.tenuta > 120)) return j({ ok: false, msg: 'La tenuta va da 10 a 120 secondi.' });
      if (f.riposo !== undefined && (f.riposo === '1') !== nodo.riposo) { nodo.riposo = f.riposo === '1'; changed = true; }
      if (f.tenuta && +f.tenuta !== nodo.tenuta) { nodo.tenuta = +f.tenuta; changed = true; }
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
  const waitN = async (f, ms = 8000) => { const t0 = Date.now(); while (Date.now() - t0 < ms) { if (f()) return true; await page.waitForTimeout(40); } return false; };
  const wait = async (f, ms = 8000) => { const t0 = Date.now(); while (Date.now() - t0 < ms) { if (await page.evaluate(f)) return true; await page.waitForTimeout(40); } return false; };
  check(await wait(() => /NOMINATIVO NON IMPOSTATO/.test(document.getElementById('stato').textContent)), 'la pagina legge le impostazioni e dice che il nominativo non c\'e\'');
  check(await page.inputValue('#freq') === '433.475' && await page.inputValue('#pow') === '17' && (await page.$$eval('#pow option', o => o.length)) === 6, 'frequenza e potenza di adesso nei campi (potenze da 17 a 2 dBm)');
  check(await page.inputValue('#rhost') === 'iu5hju.ddns.net', 'reflector proposto di partenza (modificabile)');
  check(/Wi-Fi collegato \(192\.168\.1\.50\)/.test(await page.textContent('#stato')) && /reflector non configurato/.test(await page.textContent('#stato')), 'stato: Wi-Fi con l\'indirizzo, reflector non configurato');
  // errore dal nodo: il locatore
  await page.fill('#call', 'iu5hju'); await page.fill('#loc', 'XX'); await page.click('#save');
  check(await wait(() => /locatore ha 6 caratteri/.test(document.getElementById('st').textContent)) && await page.getAttribute('#st', 'class') === 'err', 'errore del nodo (locatore): si mostra e non si riavvia');
  check(await wait(() => !document.getElementById('save').disabled), 'il pulsante torna attivo');
  await page.fill('#loc', '43.7693, 11.2559');
  check(await page.inputValue('#loc') === '43.7693, 11.2559' && /gradi decimali/.test(await page.textContent('label[for=loc]')), 'il campo posizione accetta anche le coordinate decimali (non solo 6 caratteri)');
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
  // nodo a due stati (16/12/2026): riposo acceso e tenuta 40 s di base; si cambiano e si salvano insieme
  check(await page.isChecked('#riposo') && await page.inputValue('#tenuta') === '40' && nodo.riposo === true && nodo.tenuta === 40, 'riposo acceso e tenuta 40 s di base');
  await page.fill('#tenuta', '9'); await page.click('#save');
  check(await page.evaluate(() => !document.getElementById('tenuta').checkValidity()) && nodo.tenuta === 40, 'tenuta fuori campo (9): il modulo non parte e il nodo non cambia');
  await page.fill('#tenuta', '90'); await page.uncheck('#riposo'); await page.click('#save');
  check(await wait(() => /Fatto: il nodo è ripartito/.test(document.getElementById('st').textContent), 20000) && nodo.tenuta === 90 && nodo.riposo === false && await page.inputValue('#tenuta') === '90' && !(await page.isChecked('#riposo')), 'tenuta 90 s e riposo spento salvati con un solo riavvio, e la pagina li rilegge');
  await page.check('#riposo'); await page.fill('#tenuta', '40'); await page.click('#save');
  check(await wait(() => /Fatto: il nodo è ripartito/.test(document.getElementById('st').textContent), 20000) && nodo.riposo === true && nodo.tenuta === 40, 'riposo riacceso e tenuta di base');
  check(await page.inputValue('#wpass') === '' && await page.inputValue('#rkey') === '' && await page.getAttribute('#wpass', 'placeholder') === 'salvata' && await page.getAttribute('#rkey', 'placeholder') === 'salvata', 'password e chiave non restano nei campi: «salvata»');
  check(/nominativo IU5HJU\/N/.test(await page.textContent('#stato')) && /ripetitore acceso/.test(await page.textContent('#stato')), 'lo stato mostra le nuove impostazioni');
  // niente da salvare: nessun riavvio
  await page.click('#save');
  check(await wait(() => /Niente da salvare/.test(document.getElementById('st').textContent)), 'senza modifiche: «niente da salvare» e nessun riavvio');
  await page.click('#idnow');
  check(await wait(() => /Identificativo in coda/.test(document.getElementById('idnowmsg').textContent)) && log.idnow === 1, 'pulsante «Trasmetti l\'identificativo adesso»: una richiesta al nodo e la sua risposta sulla pagina');
  // chiave del sysop (serve ai comandi via radio): si imposta dalla pagina e poi resta «salvata»
  check(await page.getAttribute('#skey', 'placeholder') === '', 'chiave del sysop non ancora impostata');
  await page.fill('#skey', '000102030405060708090a0b0c0d0e0f'); await page.click('#save');
  check(await wait(() => /Fatto: il nodo è ripartito|Niente da salvare/.test(document.getElementById('st').textContent), 20000) && nodo.skey === true && log.salva[log.salva.length - 1].skey === '000102030405060708090a0b0c0d0e0f' && await page.inputValue('#skey') === '' && await page.getAttribute('#skey', 'placeholder') === 'salvata', 'chiave del sysop salvata dalla pagina: il campo si svuota e resta «salvata»');
  // ---- aggiornamento da indirizzo (docs/ota-nodo-v3.md §9)
  check(await page.inputValue('#otaurl') === 'https://iu5hju.github.io/VoLoRa-v3/firmware-v3/nodo_t3/', 'l\'indirizzo di base e\' quello del progetto su GitHub');
  check(!(await page.$('#otafile')) && !(await page.$('#otaup')), 'il caricamento a mano del file non c\'e\' piu\'');
  check(/Versione in funzione: 120/.test(await page.textContent('#otast')) && !/firmat|chiave del sysop/i.test(await page.textContent('#otast')), 'lo stato dice la versione in funzione e non parla piu\' di firma');
  await page.fill('#otaurl', 'ftp://sbagliato/'); await page.click('#otasave');
  check(await wait(() => /Indirizzo non valido/.test(document.getElementById('otamsg').textContent)) && ota.url.startsWith('https://iu5hju'), 'indirizzo che non comincia per http: rifiutato e quello vecchio resta');
  await page.fill('#otaurl', 'https://esempio.it/fw/'); await page.click('#otasave');
  check(await wait(() => /Indirizzo salvato/.test(document.getElementById('otamsg').textContent)) && ota.url === 'https://esempio.it/fw/', 'indirizzo salvato nel nodo');
  await page.fill('#otaurl', ''); await page.click('#otasave');
  await page.waitForTimeout(600); check(ota.url.startsWith('https://iu5hju'), 'indirizzo vuoto: torna quello di base');
  await page.click('#otasearch');
  check(await wait(() => /Disponibile la versione 130 \(installata 120\)/.test(document.getElementById('otamsg').textContent), 15000) && ota.searches === 1, '«Cerca aggiornamento»: la pagina dice installata 120 e disponibile 130');
  check(/Disponibile: 130 \(più nuova\)/.test(await page.textContent('#otast')), 'lo stato mostra la versione disponibile');
  ota.wifi = false; ota.disponibile = 0; await page.click('#otasearch');
  check(await wait(() => /Manca il Wi-Fi/.test(document.getElementById('otamsg').textContent), 15000), 'senza Wi-Fi il nodo lo dice');
  ota.wifi = true;
  page.once('dialog', d => d.accept());
  await page.click('#otago');
  check(await wait(() => /Installato: il nodo si riavvia nel firmware 130 \(in prova\)\. Firmware 130 in prova/.test(document.getElementById('otamsg').textContent), 40000) && ota.downloads === 1, '«Scarica e installa»: scarica, installa, il nodo si riavvia e la pagina dice che il 130 e\' in prova');
  check(/IN PROVA/.test(await page.textContent('#otast')), 'lo stato mostra il firmware in prova');
  check(await page.$eval('#otasearch', e => e.disabled && e.classList.contains('locked')) && await page.$eval('#otago', e => e.disabled && e.classList.contains('locked')), 'in prova «Cerca» e «Scarica» sono bloccati e di un altro colore');
  check(await page.$eval('#otasave', e => !e.disabled), 'in prova «Salva l\'indirizzo» resta attivo');
  await page.click('#otaclear');
  check(await wait(() => /Annullato/.test(document.getElementById('otamsg').textContent)), '«Annulla»');
  // ---- dal 17/12/2026 l'archivio e' una pagina a parte: la pagina di configurazione non lo contiene e non legge la SD
  check(await page.$('#sdobj') === null && await page.$('#drop') === null && sdLog.any === 0, 'la pagina di configurazione non ha piu\' l\'archivio e non ha fatto nessuna richiesta alla SD (' + sdLog.any + ')');
  check(await page.$eval('a[href="/archivio"]', a => /archivio/i.test(a.textContent)), 'la pagina di configurazione ha il collegamento all\'archivio');
  await page.goto(`http://127.0.0.1:${server.address().port}/archivio`);
  await page.waitForTimeout(500);
  check(sdLog.any === 0 && sdLog.elenco === 0 && await page.$$eval('#sdobj .sdc', e => e.length) === 0, 'archivio: all\'apertura non legge niente dalla SD (nessuna richiesta, nessuna voce)');
  await page.click('#sdrefresh');
  // ---- archivio della SD: elenco a richiesta, anteprime a richiesta, scarico, caricamento con trascina e rilascia, eliminazione (13-17/12/2026)
  check(await wait(() => document.querySelectorAll('#sdobj .sdc').length === 3), 'SD: l\'elenco mostra i tre oggetti arrivati dalla radio');
  check(/Oggetti elencati: 3, .* in tutto \(SD da /.test(await page.textContent('#sdst')), 'SD: oggetti elencati, spazio e totale');
  const cards = await page.$$eval('#sdobj .sdc .info > div:first-child', e => e.map(x => x.textContent));
  check(cards[0].includes('#3') && cards[1].includes('#2 da IZ5FSN') && cards[2].includes('#1 da IZ5FSN per IK5XYZ') && cards[2].includes('immagine'), 'SD: mittente, destinatario e tipo di ogni oggetto, i piu\' recenti per primi: ' + cards.join(' | '));
  check(sdLog.file.length === 0 && await page.$('#sdobj img') === null, 'SD: l\'elenco NON ha letto nessuna foto (nessuna richiesta di file)');
  await page.click('#sdobj .sdc:nth-child(3) button.lnk');                                         // «Anteprima» della foto
  check(await wait(() => { const i = document.querySelector('#sdobj img'); return i && i.complete && i.naturalWidth === 1; }) && sdLog.file.length === 1, 'SD: la foto si legge solo quando si preme «Anteprima» (una richiesta)');
  check(await page.evaluate(() => document.querySelectorAll('#sdobj .th img').length) === 1 && (await page.evaluate(() => document.querySelector('#sdobj img').src)).startsWith('blob:'), 'SD: l\'anteprima arriva con una richiesta, non con un caricamento diretto dell\'immagine');
  check(await page.$eval('#sdobj pre', e => e.hidden), 'SD: il testo non si legge da solo');
  await page.click('#sdobj .sdc:nth-child(2) button.lnk');                                         // «Leggi il testo»
  check(await wait(() => /Sono arrivato in vetta/.test(document.querySelector('#sdobj pre').textContent)), 'SD: il testo si legge con «Leggi il testo»');
  const links = await page.$$eval('#sdobj .sdc:nth-child(3) a', a => a.map(x => [x.textContent, x.getAttribute('href'), x.getAttribute('download')]));
  check(links[0][1] === '/api/sd/file?o=1' && links[1][1] === '/api/sd/file?o=1&scarica=1' && links[1][2] === 'IZ5FSN_1.png', 'SD: «Apri» e «Scarica» (nome IZ5FSN_1.png): ' + JSON.stringify(links));
  check(await page.$eval('#sdobj .sdc', e => e.draggable), 'SD: le voci si possono trascinare fuori dalla pagina');
  const dt = await page.evaluate(() => { const c = document.querySelector('#sdobj .sdc:nth-child(3)'), d = new DataTransfer(); c.dispatchEvent(new DragEvent('dragstart', { dataTransfer: d, bubbles: true })); return d.getData('DownloadURL'); });
  check(/^image\/png:IZ5FSN_1\.png:http:\/\/127\.0\.0\.1:\d+\/api\/sd\/file\?o=1&scarica=1$/.test(dt), 'SD: trascinando fuori il browser riceve tipo, nome e indirizzo per scaricare: ' + dt);
  // rilascio di due file sulla zona
  await page.evaluate(() => { const d = new DataTransfer(); d.items.add(new File([new Uint8Array([137, 80, 78, 71, 13, 10, 26, 10, 1, 2, 3])], 'foto bella.png', { type: 'image/png' })); d.items.add(new File(['ciao dal PC'], 'nota.txt', { type: 'text/plain' }));
    const z = document.getElementById('drop'); z.dispatchEvent(new DragEvent('dragover', { dataTransfer: d, bubbles: true, cancelable: true })); z.dispatchEvent(new DragEvent('drop', { dataTransfer: d, bubbles: true, cancelable: true })); });
  check(await wait(() => document.querySelectorAll('#sdup .sdc').length === 2), 'SD: due file rilasciati sulla zona vengono caricati e compaiono in «Caricati da qui»');
  check(sdLog.up.length === 2 && sdLog.up[0].name === 'foto bella.png' && sdLog.up[0].bytes === 11 && sdLog.up[1].name === 'nota.txt' && sdLog.up[1].bytes === 11, 'SD: il nodo riceve i due file interi: ' + JSON.stringify(sdLog.up));
  check(/2 file sulla SD/.test(await page.textContent('#sdmsg')) && await page.getAttribute('#sdmsg', 'class') === 'hint ok', 'SD: messaggio «2 file sulla SD»');
  const names = await page.$$eval('#sdup .sdc .info > div:first-child', e => e.map(x => x.textContent));
  check(names.includes('foto_bella.png') && names.includes('nota.txt'), 'SD: il nome e\' ripulito (spazio -> _): ' + names.join(','));
  // file troppo grande: rifiutato dalla pagina senza mandarlo
  const upBefore = sdLog.up.length;
  await page.evaluate(() => { const d = new DataTransfer(); d.items.add(new File([new Uint8Array(8 * 1024 * 1024 + 1)], 'enorme.bin')); document.getElementById('drop').dispatchEvent(new DragEvent('drop', { dataTransfer: d, bubbles: true, cancelable: true })); });
  check(await wait(() => /Non caricati: enorme\.bin \(oltre 8\.0 MB\)/.test(document.getElementById('sdmsg').textContent)) && sdLog.up.length === upBefore, 'SD: oltre 8 MB la pagina rifiuta e non manda niente');
  // il nodo rifiuta (SD piena): il messaggio del nodo si vede
  sdFull = true;
  await page.setInputFiles('#sdfile', { name: 'x.txt', mimeType: 'text/plain', buffer: Buffer.from('x') });
  check(await wait(() => /Non caricati: x\.txt \(spazio sulla SD insufficiente\)/.test(document.getElementById('sdmsg').textContent)) && await page.getAttribute('#sdmsg', 'class') === 'hint err', 'SD: se il nodo rifiuta (SD piena) la pagina lo dice');
  sdFull = false;
  // un file lasciato fuori dalla zona non fa aprire il file nel browser
  const prevented = await page.evaluate(() => { const d = new DataTransfer(); d.items.add(new File(['a'], 'a.txt')); const e = new DragEvent('drop', { dataTransfer: d, bubbles: true, cancelable: true }); document.body.dispatchEvent(e); return e.defaultPrevented; });
  check(prevented, 'SD: un file lasciato fuori dalla zona non fa lasciare la pagina');
  // ridimensionamento prima del caricamento (stesso metodo del telefono)
  check(await page.isVisible('#sdresize') && !(await page.isChecked('#sdresize')) && await page.inputValue('#sdmax') === '10', 'SD: la casella «ridimensiona» c\'e\', spenta di base, con 10 kB');
  const grande = () => page.evaluate(async () => { const c = document.createElement('canvas'); c.width = 900; c.height = 600; const x = c.getContext('2d'); for (let i = 0; i < 4000; i++) { x.fillStyle = 'hsl(' + (i * 37 % 360) + ',70%,50%)'; x.fillRect((i * 97) % 900, (i * 61) % 600, 40, 25); } const b = await new Promise(r => c.toBlob(r, 'image/png')); window.__g = new File([b], 'paesaggio grande.png', { type: 'image/png' }); return window.__g.size; });
  const pngSize = await grande();
  const dropGrande = () => page.evaluate(() => { const d = new DataTransfer(); d.items.add(window.__g); document.getElementById('drop').dispatchEvent(new DragEvent('drop', { dataTransfer: d, bubbles: true, cancelable: true })); });
  await dropGrande();                                                                                // con la casella spenta: arriva com'e'
  check(await wait(() => /1 file sulla SD/.test(document.getElementById('sdmsg').textContent)) && sdLog.up[sdLog.up.length - 1].name === 'paesaggio grande.png' && Math.abs(sdLog.up[sdLog.up.length - 1].bytes - pngSize) < 2, 'SD: senza la casella la foto arriva intera (' + pngSize + ' byte)');
  await page.check('#sdresize'); await page.fill('#sdmax', '6'); await page.dispatchEvent('#sdmax', 'change');
  await dropGrande();
  check(await wait(() => /Ridimensionate: paesaggio grande\.png/.test(document.getElementById('sdmsg').textContent), 15000), 'SD: con la casella accesa la pagina dice cosa ha ridimensionato');
  const last = sdLog.up[sdLog.up.length - 1];
  check(last.name === 'paesaggio grande.jpg' && last.bytes > 500 && last.bytes <= 6000, 'SD: la foto arriva come JPEG sotto i 6 kB (' + last.bytes + ' byte, ' + pngSize + ' prima)');
  await page.evaluate(() => { const d = new DataTransfer(); d.items.add(new File(['solo testo'], 'appunti.txt', { type: 'text/plain' })); document.getElementById('drop').dispatchEvent(new DragEvent('drop', { dataTransfer: d, bubbles: true, cancelable: true })); });
  check(await waitN(() => sdLog.up.length && sdLog.up[sdLog.up.length - 1].name === 'appunti.txt') && sdLog.up[sdLog.up.length - 1].bytes === 10, 'SD: un file che non e\' una foto non si tocca');
  check(await page.evaluate(() => localStorage.getItem('vl_sdresize') === '1' && localStorage.getItem('vl_sdmax') === '6'), 'SD: la scelta della casella e dei kB si ricorda');
  await page.uncheck('#sdresize');
  // consegna a mano: il pulsante c'e' solo sugli oggetti con una destinataria; si conferma, si segue lo stato, esito positivo e negativo
  const goBtns = await page.$$eval('#sdobj .sdc button.lnk', b => b.map(x => x.textContent).filter(t => /^Invia a/.test(t)));
  check(goBtns.length === 1 && goBtns[0] === 'Invia a IK5XYZ', 'SD: «Invia a IK5XYZ» solo sull\'oggetto che ha una destinataria: ' + JSON.stringify(goBtns));
  let dlgText = ''; page.once('dialog', d => { dlgText = d.message(); d.accept(); });
  await page.click('#sdobj .sdc button.lnk:text("Invia a")');
  check(await wait(() => /Avviso in voce \(R5\) a IK5XYZ/.test(document.getElementById('sdmsg').textContent), 6000) && /R5/.test(dlgText) && /R10/.test(dlgText) && deliv.req[0] === '1', 'SD: l\'invio chiede conferma (spiega R5, R10 e dati) e parte per l\'oggetto 1, con la fase R5 sulla pagina');
  check(await wait(() => /avviso a R10 \(dati\) a IK5XYZ/.test(document.getElementById('sdmsg').textContent), 8000), 'SD: la pagina segue la fase: dopo R5 senza risposta, avviso a R10');
  check(await wait(() => /Consegnato a IK5XYZ\./.test(document.getElementById('sdmsg').textContent), 10000) && await page.getAttribute('#sdmsg', 'class') === 'hint ok', 'SD: a consegna finita la pagina lo dice');
  deliv.mode = 'no'; page.once('dialog', d => d.accept());
  await page.click('#sdobj .sdc button.lnk:text("Invia a")');
  check(await wait(() => /IK5XYZ non ha risposto né a R5 né a R10/.test(document.getElementById('sdmsg').textContent), 10000) && await page.getAttribute('#sdmsg', 'class') === 'hint err', 'SD: se la destinataria non risponde la pagina lo dice');
  page.once('dialog', d => d.dismiss()); const nreq = deliv.req.length;
  await page.click('#sdobj .sdc button.lnk:text("Invia a")'); await page.waitForTimeout(300);
  check(deliv.req.length === nreq, 'SD: rispondendo No alla conferma non parte niente');
  // togliere un file caricato
  page.once('dialog', d => d.accept());
  const nUp = await page.locator('#sdup .sdc').count();
  await page.click('#sdup .sdc:first-child button.lnk:text("Togli dalla SD")');
  check(await waitN(() => sdLog.togli.length === 1) && await wait(() => true) && (await page.waitForFunction(n => document.querySelectorAll('#sdup .sdc').length === n - 1, nUp, { timeout: 8000 }).then(() => true, () => false)), 'SD: «Togli dalla SD» toglie il file caricato (con conferma)');
  check(await page.$$eval('#sdobj .sdc button.lnk', b => b.filter(x => /Togli/.test(x.textContent)).length) === 0 && await page.$$eval('#sdobj .sdc button.lnk', b => b.filter(x => x.textContent === 'Elimina').length) === 3, 'SD: ogni oggetto dell\'archivio ha «Elimina» e non «Togli dalla SD»');
  // eliminare le foto mandate per prova: conferma, il nodo lavora, l'elenco si rilegge senza l'oggetto; un oggetto in uso non si tocca
  page.once('dialog', d => d.dismiss()); const nel = sdLog.elimina.length;
  await page.click('#sdobj .sdc:nth-child(3) button.lnk:text("Elimina")'); await page.waitForTimeout(300);
  check(sdLog.elimina.length === nel, 'SD: rispondendo No alla conferma non si elimina niente');
  let delText = ''; page.once('dialog', d => { delText = d.message(); d.accept(); });
  await page.click('#sdobj .sdc:nth-child(2) button.lnk:text("Elimina")');                        // l'oggetto 2: la prima volta il nodo lo sta usando
  check(await wait(() => /Non si puo': il nodo sta usando/.test(document.getElementById('sdmsg').textContent), 8000) && sdLog.elimina[sdLog.elimina.length - 1] === 2 && /#2/.test(delText) && /Non si recupera/.test(delText), 'SD: un oggetto in uso non si elimina e la pagina lo dice (la conferma avvisa che non si recupera)');
  page.once('dialog', d => d.accept());
  await page.click('#sdobj .sdc:nth-child(3) button.lnk:text("Elimina")');                        // la foto #1
  check(await wait(() => /#1 eliminato\./.test(document.getElementById('sdmsg').textContent), 8000) && await page.waitForFunction(() => document.querySelectorAll('#sdobj .sdc').length === 2, null, { timeout: 8000 }).then(() => true, () => false) && sdLog.elimina[sdLog.elimina.length - 1] === 1, 'SD: «Elimina» toglie la foto dalla SD e l\'elenco si rilegge senza');
  check(errors.length === 0, 'nessun errore nella pagina ' + errors.join(' | '));
  await browser.close(); server.close();
  console.log(fails ? fails + ' FALLITE' : 'pagina di rete del nodo: tutte le prove passate');
  process.exit(fails ? 1 : 0);
})();
