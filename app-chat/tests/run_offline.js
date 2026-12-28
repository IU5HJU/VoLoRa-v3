// Prova «SENZA INTERNET» di VoLoRa Chat (regola ferma di CLAUDE.md, 21/12/2026): la pagina si apre e funziona con OGNI richiesta di rete bloccata, e il codice di web/ non contiene
// indirizzi http/https. Percorre le schermate sopra la memoria vera: elenco vuoto, esempio, conversazione, testo in coda che sopravvive al ricaricamento, bozza, registrazione (solo aspetto),
// nuova chat, riprova, esportazione, cancellazione, importazione.
//   node tests/run_offline.js
const { chromium } = require('playwright');
const fs = require('fs'), os = require('os'), path = require('path');
const root = path.resolve(__dirname, '..');
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };

// 0) il convertitore JPEG dell'app e' lo STESSO della pagina del telefono (site/jpeg_prog.js)
check(fs.readFileSync(path.join(__dirname, '..', 'web', 'jpeg_prog.js'), 'utf8') === fs.readFileSync(path.join(__dirname, '..', '..', 'site', 'jpeg_prog.js'), 'utf8'), 'web/jpeg_prog.js e\' identico a site/jpeg_prog.js');

// 1) nessun indirizzo di rete scritto nel codice
const web = path.join(root, 'web');
const bad = [];
fs.readdirSync(web).filter(f => f !== 'mappa-osm.js' && f !== 'mappa-reflector.js' && f !== 'vendor').forEach(f => { const t = fs.readFileSync(path.join(web, f), 'utf8'); (t.match(/(https?|wss?):\/\/[^\s"')<]+/g) || []).forEach(u => bad.push(f + ': ' + u)); });
check(bad.length === 0, 'nel codice di web/ nessun indirizzo http/https/ws' + (bad.length ? ': ' + bad.join(' | ') : ''));
// sql.js (mappa di zona) e' la copia di quello del sito, byte per byte
for (const f of ['sql-wasm.js', 'sql-wasm.wasm']) check(fs.readFileSync(path.join(web, 'vendor', 'sqljs', f)).equals(fs.readFileSync(path.join(root, '..', 'site', 'vendor', 'sqljs', f))), 'web/vendor/sqljs/' + f + ' e\' identico a quello del sito');
// unica eccezione: le tessere OpenStreetMap (mappa-osm.js), usate SOLO se l'utente sceglie «Mappa»; nel file ci deve stare un solo indirizzo, quello delle tessere
{ const o2 = fs.readFileSync(path.join(web, 'mappa-reflector.js'), 'utf8'); const us2 = (o2.match(/(https?|wss?):\/\/[^\s"')<;]+/g) || []); check(us2.length === 1 && us2[0] === 'https://volora.iu5hju.it', 'mappa-reflector.js contiene solo l\'indirizzo di partenza del reflector (' + us2.join(' ') + ')'); }
{ const o = fs.readFileSync(path.join(web, 'mappa-osm.js'), 'utf8'); const us = (o.match(/(https?|wss?):\/\/[^\s"')<]+/g) || []); check(us.length === 1 && us[0].startsWith('https://tile.openstreetmap.org/'), 'mappa-osm.js contiene solo l\'indirizzo delle tessere OpenStreetMap'); }

(async () => {
  const browser = await chromium.launch(Object.assign({ args: ['--allow-file-access-from-files'] }, process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {}));       // il file: serve solo alla prova (sql.js legge il suo .wasm); nell'app e' servito da Capacitor
  const ctx = await browser.newContext({ viewport: { width: 390, height: 780 }, hasTouch: true, offline: true, acceptDownloads: true });
  const net = [];
  let allowTiles = true; const tiles = [];       // le tessere OpenStreetMap si accettano solo se la prova le aspetta (mappa di zona assente o punto fuori zona)
  await ctx.route('**/*', route => { const u = route.request().url(); if (u.startsWith('file:') || u.startsWith('data:') || u.startsWith('about:') || u.startsWith('blob:')) route.continue(); else if (allowTiles && u.startsWith('https://tile.openstreetmap.org/')) { tiles.push(u); route.fulfill({ status: 200, contentType: 'image/png', body: Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNkYPhfDwAChwGA60e6kgAAAABJRU5ErkJggg==', 'base64') }); } else { net.push(u); route.abort(); } });
  const page = await ctx.newPage();
  const errs = []; page.on('pageerror', e => errs.push(String(e))); page.on('console', m => { if (m.type() === 'error') errs.push(m.text()); });
  const items = () => page.locator('#list .it');
  const enter = async (sel) => { await page.click(sel); await page.waitForSelector('#s-chat.on #msgs .b, #s-chat.on #msgs .empty'); await page.waitForTimeout(150); };
  const openMenu = async (label) => { await page.click('#menu'); await page.click('#modal .mi:has-text("' + label + '")'); };
  await page.goto('file://' + path.join(root, 'web', 'index.html'));
  await page.waitForSelector('#list .empty');

  check(await items().count() === 0 && (await page.textContent('#list')).includes('Nessuna chat') && (await page.textContent('#mem')).includes('0 messaggi'), 'senza rete e senza messaggi: elenco vuoto e memoria a zero');
  await page.evaluate(async () => { await window.VLCHAT.loadSample(); await window.VLCHAT.renderList(); }); await page.waitForSelector('#list .it');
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

  // MeshCom e' nel menu (sezione MeshCom), non piu' sotto la chat
  check(await page.isHidden('#mc') || (await page.$('#mc')) === null, 'la spunta MeshCom non e\' piu\' sotto la chat');
  await page.click('#back'); await page.waitForSelector('#s-list.on #list .it');
  await openMenu('MeshCom'); check(await page.isVisible('#mc'), 'il menu ha la sezione MeshCom con la spunta');
  await page.check('#mc'); await page.click('#m-btns button:has-text("Chiudi")');
  check(await page.evaluate(() => localStorage.getItem('vl_meshcom')) === '1', 'la spunta MeshCom si ricorda');
  await enter('#list .it >> nth=0');
  await page.fill('#txt', 'Ciao \u00e8 tutto ok'); await page.click('#send'); await page.waitForTimeout(150);
  check(await page.inputValue('#txt') === 'Ciao \u00e8 tutto ok', 'compatibile MeshCom: un testo con l\'accento non parte e resta nella casella');
  await page.evaluate(() => { localStorage.setItem('vl_meshcom', '0'); }); await page.fill('#txt', '');
  // via nodo: Diretto / Via nodo, campo del nodo, ricordato per chat
  check(await page.isHidden('#v-call'), 'di base: invio diretto, il campo del nodo non si vede');
  await page.click('#v-nodo'); check(await page.isVisible('#v-call'), 'Via nodo: compare il campo del nodo');
  await page.fill('#txt', 'senza nodo'); await page.click('#send'); await page.waitForTimeout(150);
  check(await page.inputValue('#txt') === 'senza nodo', 'via nodo senza nominativo: il testo non parte');
  await page.fill('#v-call', 'iu5hju/n'); await page.click('#send'); await page.waitForTimeout(200);
  check(await page.inputValue('#txt') === '' && (await page.textContent('#msgs')).includes('senza nodo'), 'via nodo con nominativo: il testo parte');
  check(await page.evaluate(() => localStorage.getItem('vl_via:' + document.getElementById('c-name').textContent) !== null || Object.keys(localStorage).some(k => k.indexOf('vl_via:') === 0)), 'il nodo si ricorda per la chat');
  await page.click('#v-dir'); check(await page.isHidden('#v-call'), 'Diretto: il campo sparisce');
  await page.fill('#txt', '');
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
  check(exp.format === 'vl-chat-export-1' && exp.messages.length === 10 && /^volora-chat-\d{8}\.json$/.test(dl.suggestedFilename()), 'l\'esportazione e\' un file con 10 messaggi (' + dl.suggestedFilename() + ')');
  await openMenu('Cancella tutto'); await page.click('#m-btns button:has-text("Cancella tutto")');
  await page.waitForSelector('#list .empty');
  check(await items().count() === 0, 'cancella tutto: elenco vuoto');
  await page.setInputFiles('#imp', tmp); await page.waitForSelector('#list .it');
  check(await items().count() >= 5 && (await page.textContent('#mem')).includes('10 messaggi'), 'importando il file tornano le chat e i 10 messaggi');
  await page.setInputFiles('#imp', tmp); await page.waitForTimeout(500);
  check((await page.textContent('#mem')).includes('10 messaggi'), 'importare di nuovo lo stesso file non crea doppioni');
  fs.rmSync(tmp, { force: true });

  await enter('#list .it:has-text("IU5SEK/N")');
  await page.click('#cmenu'); await page.click('#modal .mi:has-text("Cancella questa chat")'); await page.click('#m-btns button:has-text("Cancella")');
  await page.waitForSelector('#s-list.on');
  check(!(await page.textContent('#list')).includes('IU5SEK/N'), 'si cancella una chat con la conferma');

  // Scheda Bluetooth (passo 3a): nel browser la voce dice che serve l'app; con un plugin finto la pagina cerca, sceglie, mostra lo stato e il diario
  await openMenu('Scheda Bluetooth');
  check((await page.textContent('#m-body')).includes('solo nell\'app per Android'), 'nel browser la voce «Scheda Bluetooth» dice che serve l\'app per Android');
  await page.click('#m-btns button:has-text("Chiudi")');
  const p2 = await ctx.newPage(); p2.on('pageerror', e => errs.push(String(e)));
  await p2.addInitScript(() => { window.__attesaTelMs = 2500; });       // la prova non aspetta 15 s
  await p2.addInitScript(() => { Object.defineProperty(navigator, 'onLine', { get: () => window.__online !== false, configurable: true }); });       // la prova decide se «c'e' rete»
  await p2.addInitScript(() => {
    let ls4 = [], ls3 = [], ls2 = [], st = { stato: 'spento', dettaglio: '', addr: '', nome: '', mtu: 0, ricolleghi: 0, etaS: 0 }, ls = [];
    const fire = () => ls.forEach(f => f(Object.assign({}, st)));
    window.__ev = e => ls3.forEach(f => f(e));                       // prova: la scheda manda un evento di invio
    window.__rx = o => { st = Object.assign({}, st, o, { rxT: Date.now() }); fire(); };       // prova: la scheda manda E_RXSTATE
    const P = {
      stato: async () => Object.assign({}, st, window.__setSt || {}),
      permessi: async () => ({ bluetooth: true, notifiche: true }),
      cerca: async () => { await new Promise(r => setTimeout(r, 100)); return { schede: [{ addr: 'AA:BB:CC:DD:EE:FF', nome: 'VoLoRa-T3', rssi: -52 }] }; },
      scegli: async o => { st = { stato: 'collego', dettaglio: o.addr, addr: o.addr, nome: o.nome, mtu: 0, ricolleghi: 0, etaS: 0 }; fire(); setTimeout(() => { st.stato = 'pronto'; st.dettaglio = 'servizio VoLoRa V3 trovato, MTU 247'; st.mtu = 247; fire(); }, 150); return Object.assign({}, st); },
      comando: async o => { (window.__cmd = window.__cmd || []).push(o.testo); if (o.testo === 'MODO DATI') setTimeout(() => { st.modo = 'dati'; fire(); }, 400); if (o.testo === 'MODO VSTD') setTimeout(() => { st.modo = ''; fire(); }, 200); },
      scollega: async () => { st = { stato: 'spento', dettaglio: 'scollegata dall\'utente', addr: st.addr, nome: st.nome, mtu: 0, ricolleghi: 0, etaS: 0 }; fire(); return Object.assign({}, st); },
      esci: async () => { window.__esci = true; },
      microfono: async () => ({ microfono: true }),
      registra: async () => { window.__reg = (window.__reg || 0) + 1; },
      fermaRegistra: async o => { window.__fermaReg = o; return { vuoto: false, b64: btoa('\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0a\x0b\x0c'), frames: 2, ms: 80 }; },
      riproduci: async o => { window.__riprod = o.b64.length; },
      fermaRiproduci: async () => { window.__fermaRiprod = true; },
      locatore: async o => { st = Object.assign({}, st, { posLoc: o.loc, posSorgente: o.loc ? 'locatore' : 'nessuna' }); window.__loc = o.loc; fire(); return Object.assign({}, st); },
      invia: async o => { window.__inv = o; setTimeout(() => ls3.forEach(f => f({ id: o.id, fase: 'inizio', pct: 0, esito: -1, codice: 0, motivo: 0, eta: 0, rung: -1 })), 5); setTimeout(() => ls3.forEach(f => f({ id: o.id, fase: 'chiedo', pct: 0, esito: -1, codice: 0, motivo: 0, eta: 0, rung: -1 })), 8); setTimeout(() => ls3.forEach(f => f({ id: o.id, fase: 'si', pct: 0, esito: -1, codice: 0, motivo: 0, eta: 0, rung: -1 })), 14); setTimeout(() => ls3.forEach(f => f({ id: o.id, fase: 'invio', pct: 0, esito: -1, codice: 0, motivo: 0, eta: 200, rung: 7 })), 20); setTimeout(() => ls4.forEach(f => f({ id: o.id, phase: 1, cur: 10, target: -1, rec: 0, exp: 0, level: 0, fresh: 0 })), 30); setTimeout(() => ls4.forEach(f => f({ id: o.id, phase: 4, cur: 10, target: 7, rec: 8, exp: 8, level: -112, fresh: 1 })), 40); setTimeout(() => ls4.forEach(f => f({ id: o.id, phase: 5, cur: 7, target: -1, rec: 0, exp: 0, level: 0, fresh: 0 })), 50); setTimeout(() => ls4.forEach(f => f({ id: o.id, phase: 5, cur: 1, target: -1, rec: 0, exp: 0, level: 0, fresh: 0 })), 110); setTimeout(() => ls3.forEach(f => f({ id: o.id, fase: 'avanza', pct: 50, esito: -1, codice: 0, motivo: 0 })), 80); setTimeout(() => ls3.forEach(f => f({ id: o.id, fase: 'fine', pct: 100, esito: 0, codice: 0, motivo: 0 })), window.__fineMs || 250); },
      inbox: async () => ({ arrivi: (window.__arrivi || []).filter(a => !(window.__tolti || []).includes(a.n)) }),
      inboxDati: async o => ({ b64: btoa('Ciao dal mare!') }),
      inboxTogli: async o => { (window.__tolti = window.__tolti || []).push(o.n); },
      puntiTx: async () => ({ testo: (window.__ptx || []).join('\n') }),
      telFatti: async () => { const r = { ids: (window.__telIds || []).join(',') }; window.__telIds = []; return r; },
      viste: async () => ({ testo: (window.__viste || []).join('\n') }),
      nodi: async () => ({ testo: window.__nodi || '' }),
      reflector: async o => { window.__reflUrl = o.url; if (window.__reflFail) throw new Error('nessuna rete o reflector non raggiungibile'); return { testo: window.__refl || '' }; },
      puntiTxSvuota: async () => { window.__ptx = []; },
      versione: async () => ({ nome: 'v-prova', codice: 123 }),
      aggiorna: async () => { window.__agg = true; setTimeout(() => ls2.forEach(f => f({ fase: 'scarico', percento: 40, messaggio: '1600 kB' })), 50); },
      diario: async () => ({ testo: '10:00:00 collego\n10:00:01 pronto\n' }),
      addListener: (n, f) => { if (n === 'stato') ls.push(f); if (n === 'aggiorna') ls2.push(f); if (n === 'invio') ls3.push(f); if (n === 'fase') ls4.push(f); }
    };
    window.__arrivi = [{ n: 7, tipo: 'text', da: 'IZ5FSN', a: '', ts: Date.now(), size: 14, crc: 99, rssi: -90, snr: 5, route: 2 }, { n: 9, tipo: 'percorso', da: 'IZ5FSN', a: '', ts: Date.now() + 2, size: 14, crc: 99, route: 3 }, { n: 8, tipo: 'text', da: 'IK5PWR', a: 'CQ', ts: Date.now() + 1, size: 14, crc: 100, rssi: -95, snr: 3, route: 1 }];
    window.Capacitor = { isNativePlatform: () => true, nativePromise: (pl, m, o) => P[m](o), addListener: (pl, n, f) => P.addListener(n, f) };   // come il ponte nativo vero: SENZA registerPlugin
  });
  await p2.goto('file://' + path.join(root, 'web', 'index.html')); await p2.waitForSelector('#list .empty, #list .it');
  await p2.waitForSelector('#list .it:has-text("IZ5FSN")');
    check((await p2.locator('#list .it:has-text("CQ \u00b7 tutti")').textContent()).includes('IK5PWR: Ciao dal mare!') && (await p2.locator('#list .it:has-text("IZ5FSN")').textContent()).includes('Ciao dal mare!'), 'un arrivo diretto a «CQ» va nella chat «CQ · tutti» (con il mittente), uno diretto nella chat del mittente');
  check((await p2.textContent('#list')).includes('Ciao dal mare!') && await p2.evaluate(() => (window.__tolti || []).includes(7)), 'un arrivo della cassetta entra nella chat del mittente e viene tolto dalla cassetta');
  // la bolla dice come e' arrivato il messaggio (27/12/2026): ripetuto da un nodo o diretto dalla scheda del mittente
  await p2.click('#list .it:has-text("IZ5FSN")'); await p2.waitForSelector('#msgs .meta');
  check((await p2.textContent('#msgs')).includes('dal nodo e diretto'), 'la bolla di un messaggio arrivato dal nodo E in diretta (aggiornamento del percorso) dice «dal nodo e diretto»');
  await p2.click('#back'); await p2.click('#list .it:has-text("CQ \u00b7 tutti")'); await p2.waitForSelector('#msgs .meta');
  { const t = await p2.textContent('#msgs'); check(t.includes('diretto') && !t.includes('ripetuto da un nodo'), 'la bolla di un messaggio diretto dice «diretto»'); }
  await p2.click('#back');
  check((await p2.textContent('#ver')).includes('versione v-prova'), 'l\'elenco mostra «versione» e il numero dato dal plugin');
  check((await p2.textContent('#conn-t')).includes('non collegata'), 'con il plugin: «scheda non collegata» all\'avvio');
  // La mia posizione (25/12/2026): locatore a 6 caratteri e coordinate nei tre formati, senza rete
  await p2.evaluate(() => { window.__setSt = { lat: 43.79944, lon: 10.88019, latEtaS: 7, posSorgente: 'gps' }; });
  await p2.click('#menu'); await p2.click('#modal .mi:has-text("La mia posizione")');
  const pb = await p2.textContent('#m-body');
  check(pb.includes('JN53') && /JN53[A-Z]{2}/.test(pb) && pb.includes('43.79944\u00b0 N') && pb.includes('10.88019\u00b0 E') && pb.includes('43\u00b0 47.966\u2032 N') && pb.includes('43\u00b0 47\u2032 58.0\u2033 N') && pb.includes('GPS del telefono'), 'La mia posizione: locatore a 6 caratteri e i tre formati di coordinate (' + (pb.match(/JN53[A-Z]{2}/) || ['?'])[0] + ')');
  await p2.click('#m-btns button:has-text("Chiudi")'); await p2.evaluate(() => { window.__setSt = null; });
  // Nodi vicini (lista dei nodi come messaggio di servizio, 25/12/2026)
  await p2.evaluate(() => { window.__nodi = Date.now() + '\nIK5PWR/N\nNODI IU5HJU/N 440000 JN53kt46;IK5PWR/N 433475 -'; });
  await p2.click('#menu'); await p2.click('#modal .mi:has-text("Nodi vicini")');
  await p2.waitForSelector('#m-body .it');
  const nb = await p2.textContent('#m-body');
  check(nb.includes('IU5HJU/N') && nb.includes('440.000 MHz') && nb.includes('JN53kt46') && nb.includes('IK5PWR/N') && nb.includes('posizione ?') && nb.includes('Lista di IK5PWR/N'), 'Nodi vicini: la lista del nodo con frequenza, locatore e «posizione ?» per chi non la dice');
  await p2.click('#m-btns button:has-text("Chiudi")');
  await p2.click('#menu'); await p2.click('#modal .mi:has-text("Scheda Bluetooth")');
  check((await p2.textContent('#m-body')).includes('nessuna scheda scelta'), 'la finestra dice che nessuna scheda e\' scelta');
  await p2.click('#m-btns button:has-text("Cerca schede")'); await p2.waitForSelector('#m-body .mi:has-text("VoLoRa-T3")');
  check((await p2.textContent('#m-body')).includes('AA:BB:CC:DD:EE:FF'), 'la ricerca elenca la scheda trovata');
  await p2.click('#m-body .mi:has-text("VoLoRa-T3")'); await p2.waitForFunction(() => document.getElementById('conn-t').textContent.includes('collegata \u00b7'));
  check((await p2.textContent('#conn-t')).includes('VoLoRa-T3'), 'scelta la scheda la barra dice «collegata · VoLoRa-T3»');
  await p2.waitForFunction(() => window.__inv, null, { timeout: 8000 });
  const inv = await p2.evaluate(() => window.__inv);
  check(inv && inv.id > 0 && /^[A-Z0-9\/]{2,12}$/.test(inv.dest) && inv.testo.length > 0, 'scheda pronta: parte da solo il primo testo in coda (' + inv.dest + ': «' + inv.testo + '»)');
  check(inv.msg === true, 'un testo corto parte come messaggio autonomo (C_MSG_SEND), non come oggetto');
  await p2.waitForTimeout(600);
  const stFin = await p2.evaluate(async id => (await window.VLCHAT.store.getMessage(id)).state, inv.id);
  check(stFin === (inv.dest === 'CQ' ? 'sent' : 'delivered'), 'a fine invio il messaggio diventa «' + stFin + '» (consegnato per un diretto, inviato per un CQ)');
  // via nodo: il nodo prende in carico e dice che cosa ha saputo dal reflector (fascia 4 = 1-3 ore)
  const idN = await p2.evaluate(async () => { const m = await window.VLCHAT.store.addMessage({ dir: 'out', kind: 'text', to: 'IZ5FSN', text: 'via nodo prova', state: 'sending', meta: { via: 'IU5HJU/N' } }); return m.id; });
  await p2.evaluate(id => { window.__ev({ id: id, fase: 'nodo', pct: 60, esito: -1, codice: 0, motivo: 0, eta: 0, rung: -1 }); window.__ev({ id: id, fase: 'rete', pct: 4, esito: -1, codice: 0, motivo: 0, eta: 0, rung: -1 }); }, idN);
  let mN = {}; for (let k = 0; k < 40 && mN.rete !== 4; k++) { await p2.waitForTimeout(100); mN = await p2.evaluate(async id => (await window.VLCHAT.store.getMessage(id)).meta, idN); }
  check(mN.nodo === true && mN.rete === 4 && mN.via === 'IU5HJU/N', 'via nodo: il nodo ha preso in carico (nodo) e la fascia di eta\' del destinatario e\' nel messaggio (rete 4)');
  await p2.evaluate(() => { window.__inv = null; });
  const mem = await p2.evaluate(async () => (await window.VLCHAT.store.listChats()).length);
  check(mem > 0, 'la memoria ha le chat dopo l\'invio');
  await p2.click('#menu'); await p2.click('#modal .mi:has-text("Diario")');
  check((await p2.textContent('#m-body')).includes('10:00:01 pronto'), 'il diario ha una voce sua nel menu e si vede');
  await p2.evaluate(() => { window.__copiato = null; Object.defineProperty(navigator, 'clipboard', { value: { writeText: async t => { window.__copiato = t; } }, configurable: true }); });
  await p2.click('#m-btns button:has-text("Copia ultime 150")'); await p2.waitForTimeout(200);
  check((await p2.evaluate(() => window.__copiato) || '').includes('10:00:01 pronto'), 'il pulsante «Copia il diario» mette il diario negli appunti');
  await p2.click('#m-btns button:has-text("Chiudi")');
  await p2.click('#menu'); await p2.click('#modal .mi:has-text("Aggiorna l\'app")');
  check((await p2.textContent('#m-body')).includes('v-prova') && (await p2.textContent('#m-body')).includes('Serve Internet solo adesso'), 'la finestra «Aggiorna l\'app» mostra la versione e dice che Internet serve solo ora');
  check(await p2.evaluate(() => !window.__agg), 'aprire l\'app NON avvia l\'aggiornamento da solo');
  await p2.click('#m-btns button:has-text("Aggiorna ora")'); await p2.waitForFunction(() => document.getElementById('m-body').textContent.includes('40%'));
  check(await p2.evaluate(() => window.__agg === true), '«Aggiorna ora» chiama il plugin e mostra l\'avanzamento (40%)');
  await p2.click('#m-btns button:has-text("Chiudi")');
  await p2.click('#menu'); await p2.click('#modal .mi:text-matches("^Posizione")');
  check((await p2.textContent('#m-body')).includes('Alla scheda va: nessuna'), 'la finestra Posizione dice che per ora non c\'e\' nessuna posizione');
  await p2.fill('#m-body input', 'jn53ML'); await p2.click('#m-btns button:has-text("Salva locatore")'); await p2.waitForTimeout(200);
  check(await p2.evaluate(() => window.__loc) === 'jn53ML' && (await p2.textContent('#m-body')).includes('locatore di riserva'), 'il locatore si salva e la finestra dice che alla scheda va il locatore');
  await p2.click('#m-btns button:has-text("Chiudi")');
  // vocale nativo (4a): tieni premuto, rilascia, il vocale si salva con i suoi byte; il tasto play chiama il plugin
  await p2.click('#list .it:has-text("IZ5FSN")'); await p2.waitForSelector('#s-chat.on');
  const nV0 = await p2.locator('#msgs .vm').count();
  const mic2 = await p2.locator('#mic').boundingBox();
  await p2.mouse.move(mic2.x + mic2.width / 2, mic2.y + mic2.height / 2); await p2.mouse.down(); await p2.waitForTimeout(900);
  check(await p2.isVisible('#rec') && await p2.evaluate(() => window.__reg === 1), 'tenendo premuto il microfono parte la registrazione nativa');
  await p2.mouse.up(); await p2.waitForFunction(() => window.__fermaReg, null, { timeout: 5000 }); await p2.waitForTimeout(400);
  check(await p2.evaluate(() => window.__fermaReg.annulla === false) && await p2.locator('#msgs .vm').count() === nV0 + 1, 'rilasciando il vocale si salva nella chat');
  const play = p2.locator('#msgs .vm .play').last();
  check(await play.isEnabled(), 'il tasto play e\' attivo nell\'app');
  await play.click(); await p2.waitForTimeout(200);
  check(await p2.evaluate(() => window.__riprod === 16), 'play: il plugin riceve i 12 byte del vocale (16 caratteri base64)');
  await p2.evaluate(() => { window.__fermaReg = null; });
  await p2.mouse.move(mic2.x + mic2.width / 2, mic2.y + mic2.height / 2); await p2.mouse.down(); await p2.waitForTimeout(700);
  await p2.mouse.move(mic2.x - 150, mic2.y + mic2.height / 2); await p2.mouse.up(); await p2.waitForFunction(() => window.__fermaReg, null, { timeout: 5000 });
  check(await p2.evaluate(() => window.__fermaReg.annulla === true) && await p2.locator('#msgs .vm').count() === nV0 + 1, 'scorrendo a sinistra il vocale si annulla e non si salva');
  await p2.click('#back'); await p2.waitForSelector('#s-list.on');
  // immagini (3d): allegare, preset con tempo stimato, compressione a JPEG progressivo, invio
  await p2.click('#list .it:has-text("IZ5FSN")'); await p2.waitForSelector('#s-chat.on');
  const png = Buffer.from((await p2.evaluate(() => { const c = document.createElement('canvas'); c.width = 640; c.height = 480; const x = c.getContext('2d'); for (let i = 0; i < 40; i++) { x.fillStyle = 'hsl(' + (i * 9) + ',70%,50%)'; x.fillRect(i * 16, (i * 37) % 400, 90, 70); } return c.toDataURL('image/png'); })).split(',')[1], 'base64');
  await p2.evaluate(() => { window.__inv = null; });
  await p2.setInputFiles('#imgin', { name: 'foto.png', mimeType: 'image/png', buffer: png });
  await p2.waitForSelector('#m-body .preset');
  check(await p2.locator('#m-body .preset').count() === 4 && (await p2.textContent('#m-body')).includes('circa 12 s a R7') && (await p2.textContent('#m-body')).includes('circa 25 s a R7') && (await p2.textContent('#m-body')).includes('circa 100 s a R7'), 'quattro preset con il tempo stimato (12 s, 25 s, 100 s a R7, e il massimo di 64 kB)');
  await p2.waitForFunction(() => /livell/.test(document.getElementById('m-body').textContent), null, { timeout: 15000 });
  const infoImg = await p2.textContent('#m-body');
  check(/3 livelli/.test(infoImg), 'l\'immagine e\' un JPEG progressivo a 3 livelli (' + (infoImg.match(/\d+×\d+ pixel[^.]*/) || [''])[0] + ')');
  await p2.evaluate(() => { window.__fineMs = 900; });          // la fine arriva dopo un po': cosi' si guarda la bolla durante l'invio
  await p2.click('#m-btns button:has-text("Invia")');
  // la scheda e' in Voce (nessun «modo Dati» dalla scheda): prima dell'immagine l'app chiede di passare ai Dati e manda MODO DATI
  await p2.waitForSelector('#m-title:has-text("Passo ai Dati")', { timeout: 8000 });
  check(!(await p2.evaluate(() => window.__inv && window.__inv.kind === 2)), 'con la scheda in Voce l\'immagine NON parte prima del passaggio ai Dati');
  await p2.click('#m-btns button:has-text("Passo ai Dati")');
  await p2.waitForFunction(() => (window.__cmd || []).includes('MODO DATI'), null, { timeout: 8000 });
  check(true, 'dopo il «si» l\'app manda alla scheda il comando MODO DATI');
  await p2.waitForFunction(() => window.__inv && window.__inv.kind === 2, null, { timeout: 12000 });
  { const t = await p2.evaluate(() => new Promise(res => { const t0 = Date.now(); (function g() { const rr = document.querySelectorAll('#msgs .rl'); const r = rr[rr.length - 1]; const x = r ? r.textContent : ''; if (/R1\b/.test(x) && /dati: circa/.test(x)) return res(x); if (Date.now() - t0 > 2000) return res(x); setTimeout(g, 10); })(); }));
    check(/R1\b/.test(t) && /dati: circa \d+ s/.test(t) && !/lento/.test(t), 'a R1 FSK la bolla NON dice «lento»: il tempo dei dati si ricalcola per il gradino in uso (' + t.replace(/\s+/g, ' ').slice(0, 90) + ')'); }
  await p2.evaluate(() => { window.__fineMs = 250; });
  await p2.waitForTimeout(900);
  check(await p2.locator('.modobar:visible').count() >= 1, 'la scheda e\' in Dati: compare la barra «Torna in Voce standard»');
  check(await p2.evaluate(() => { const b = [...document.querySelectorAll('.modobar')].find(x => x.offsetParent), m = document.getElementById('msgs'); return !!b && b.getBoundingClientRect().bottom <= m.getBoundingClientRect().top + 1; }), 'la barra gialla sta fissa in alto, sotto l\'intestazione e sopra i messaggi (anche dentro la chat)');
  check(await p2.evaluate(() => { try { return localStorage.getItem('vl_dati_ok') === '1'; } catch (e) { return false; } }), 'la scelta di passare ai Dati si ricorda');
  const oi = await p2.evaluate(() => window.__inv);
  check(oi.kind === 2 && oi.dest === 'IZ5FSN' && oi.ends.length === 3 && oi.w > 0 && oi.h > 0 && oi.b64.length > 500, 'l\'invio passa al plugin: tipo immagine, 3 livelli, ' + oi.w + 'x' + oi.h + ', ' + Math.round(oi.b64.length * 0.75) + ' byte');
  await p2.waitForTimeout(500);
  await p2.waitForFunction(() => [...document.querySelectorAll('.modobar button')].some(b => b.disabled && b.textContent.includes('Aspetto la conferma del telefono')), null, { timeout: 3000 });
  check(true, 'a invio finito il pulsante «Torna in Voce standard» aspetta la conferma del telefono (disabilitato)');
  await p2.waitForSelector('#m-title:has-text("Immagine inviata")', { timeout: 8000 });
  await p2.waitForFunction(() => [...document.querySelectorAll('.modobar button')].every(b => !b.disabled && b.textContent.includes('Torna in Voce standard')), null, { timeout: 3000 });
  check(true, 'passato il tempo (senza conferma) il pulsante si riattiva e l\'app chiede se tornare in Voce standard (non torna da sola)');
  await p2.click('#m-btns button:has-text("Resto in Dati")');
  await p2.click('.modobar:visible button'); await p2.waitForFunction(() => (window.__cmd || []).includes('MODO VSTD'), null, { timeout: 5000 });
  check(true, 'il pulsante della barra manda MODO VSTD (ritorno in Voce solo a comando)');
  await p2.waitForFunction(() => Array.prototype.every.call(document.querySelectorAll('.modobar'), b => b.hidden), null, { timeout: 5000 });
  check(true, 'tornata in Voce la barra sparisce');
  check(await p2.locator('#msgs .pic').count() >= 1, 'nella chat compare la bolla con l\'immagine');
  // zoom e scheda File e immagini (v34)
  await p2.locator('#msgs .pic').last().click(); await p2.waitForSelector('#s-zoom.on');
  await p2.waitForFunction(() => { const i = document.getElementById('z-img'); return i.complete && i.naturalWidth > 0; });
  check(await p2.evaluate(() => document.getElementById('z-img').naturalWidth > 0), 'un tocco sull\'immagine la apre a schermo intero');
  const t1 = await p2.evaluate(() => document.getElementById('z-img').style.transform);
  const bx = await p2.locator('#z-stage').boundingBox(); const cx = bx.x + bx.width / 2, cy = bx.y + bx.height / 2;
  await p2.mouse.dblclick(cx, cy);
  const t2 = await p2.evaluate(() => document.getElementById('z-img').style.transform);
  check(t1 !== t2 && /scale\(2\.5\)/.test(t2), 'il doppio tocco ingrandisce (2,5x)');
  await p2.mouse.dblclick(cx, cy);
  check(/scale\(1\)/.test(await p2.evaluate(() => document.getElementById('z-img').style.transform)), 'un secondo doppio tocco torna a 1x');
  await p2.click('#z-back'); await p2.waitForSelector('#s-chat.on');
  await p2.click('#back'); await p2.waitForSelector('#s-list.on');
  // tre spunte (25/12/2026): 1 grigia = trasmesso, 1 verde = la scheda del destinatario ha risposto, 2 verdi = il TELEFONO del destinatario l'ha ricevuto
  { const ids = await p2.evaluate(async () => { const S = window.VLCHAT.store; const a = await S.addMessage({ dir: 'out', kind: 'text', to: 'IZ5FSN', text: 'spunte uno', state: 'sent' }), b = await S.addMessage({ dir: 'out', kind: 'text', to: 'IZ5FSN', text: 'spunte due', state: 'delivered' }); await window.VLCHAT.openChat('IZ5FSN'); return [a, b]; });
    await p2.waitForSelector('#msgs .b:has-text("spunte due")');
    const tk = async t => (await p2.locator('#msgs .b:has-text("' + t + '") .tick').first().textContent()).trim();
    check(await tk('spunte uno') === '\u2713' && await tk('spunte due') === '\u2713', 'trasmesso e consegnato alla scheda: una spunta ciascuno (' + await tk('spunte uno') + ' ' + await tk('spunte due') + ')');
    check((await p2.locator('#msgs .b:has-text("spunte due")').textContent()).includes('alla scheda del destinatario'), 'la spunta verde dice «alla scheda del destinatario»');
    const id2 = typeof ids[1] === 'object' ? ids[1].id : ids[1];
    await p2.evaluate(id => { window.__telIds = [id]; window.__ev({ id: id, fase: 'telefono', pct: 100, esito: 0, codice: 0, motivo: 0, eta: 0, rung: -1 }); }, id2);
    await p2.waitForFunction(() => [...document.querySelectorAll('#msgs .b')].some(b => b.textContent.includes('spunte due') && b.querySelector('.tick') && b.querySelector('.tick').textContent.trim() === '\u2713\u2713'), null, { timeout: 5000 });
    check((await p2.locator('#msgs .b:has-text("spunte due")').textContent()).includes('ricevuto dal telefono'), 'conferma del telefono: due spunte verdi e «ricevuto dal telefono»');
    await p2.click('#back'); await p2.waitForSelector('#s-list.on'); }
  // ricezione in corso: scheda con le fasi sopra l'elenco (E_RXSTATE, v35)
  await p2.evaluate(() => window.__rx({ stato: 'pronto', schedaCall: 'IU5HJU', rxFase: 1, rxValore: 4, rxDa: 'IZ5FSN', rxCosa: 'IMG 15KB' }));
  await p2.waitForSelector('#s-list .rxcard:not([hidden])');
  const c1 = await p2.textContent('#s-list .rxcard');
  check(c1.includes('IZ5FSN vuole mandarti immagine 15 kB') && c1.includes('fra 4 s') && c1.includes('Annulla'), 'fase 1: chi manda, cosa, secondi al SI automatico e pulsanti');
  await p2.evaluate(() => window.__rx({ rxFase: 2, rxValore: 0 })); await p2.waitForTimeout(1100);
  check((await p2.textContent('#s-list .rxcard')).includes('si riavvia in modo Dati'), 'fase 2: la scheda si riavvia in Dati');
  await p2.evaluate(() => window.__rx({ rxFase: 3 })); await p2.waitForTimeout(1100);
  check((await p2.textContent('#s-list .rxcard')).includes('aspetto IZ5FSN'), 'fase 3: pronta, aspetta il mittente');
  await p2.evaluate(() => window.__rx({ rxFase: 4, rxValore: 40 })); await p2.waitForTimeout(1100);
  check((await p2.textContent('#s-list .rxcard')).includes('40%') && await p2.locator('#s-list .rxcard .rb i').count() === 1, 'fase 4: percentuale e barra');
  await p2.evaluate(() => window.__rx({ rxFase: 0 })); await p2.waitForTimeout(1100);
  check(await p2.locator('#s-list .rxcard:not([hidden])').count() === 0, 'fase 0: la scheda sparisce');
  // mappa: solo i punti trasmessi (E_POSTX) e il punto di adesso, nessuna scia GPS (v36)
  await p2.evaluate(() => { const n = Date.now(); window.__ptx = [(n - 900000) + ';0;1;438750000;110300000', (n - 300000) + ';0;1;438760000;110310000', (n - 60000) + ';1;1;438770000;110320000']; window.__rx({ stato: 'pronto', lat: 43.878, lon: 11.033, latEtaS: 3 }); });
  await p2.evaluate(() => { const n = Date.now(); window.__viste = ['IZ5FSN;438772000;110325000;1;' + (n - 120000) + ';0;10;-97;6;' + (n - 120000) + ';0', 'IK5PWR;438700000;110200000;1;' + (n - 600000) + ';1;5;-105;1;0;' + (n - 600000)]; });
  check(await p2.evaluate(() => { const d = document.querySelector('#s-list .nav div'), c = getComputedStyle(d); return parseFloat(c.borderTopLeftRadius) >= 8 && parseFloat(c.borderTopWidth) >= 1 && c.boxShadow !== 'none' && getComputedStyle(document.querySelector('#s-list .nav .on')).backgroundColor !== 'rgba(0, 0, 0, 0)' && parseFloat(c.minHeight) >= 40; }), 'le voci in basso sono TASTI (riquadro, ombra, voce attiva piena)');
  await p2.click('#s-list .nav [data-tab=map]'); await p2.waitForSelector('#s-map.on #m-info b');
  check((await p2.textContent('#m-info')).includes('Ultimo punto trasmesso') && (await p2.textContent('#m-info')).includes('voce a R5'), 'mappa: ultimo punto trasmesso con ora e tipo');
  check((await p2.textContent('#m-sum')).includes('3 punti'), 'mappa: tre punti trasmessi (nessun punto GPS in piu\')');
  await p2.evaluate(() => { const n = Date.now(); window.__vistaVecchia = 'IZ5OLD;438600000;110100000;1;' + (n - 18 * 3600000) + ';0;10;-97;6;' + (n - 18 * 3600000) + ';0'; window.__viste = [...window.__viste, window.__vistaVecchia]; });
  await p2.selectOption('#m-trace', '0'); await p2.waitForTimeout(200);
  check((await p2.textContent('#m-sum')).includes('3 stazioni'), 'Tracce sempre: anche la stazione sentita 18 ore fa si vede (3 stazioni)');
  await p2.selectOption('#m-trace', '900000'); await p2.waitForTimeout(250);
  check((await p2.textContent('#m-sum')).includes('2 punti') && (await p2.textContent('#m-trace-n')).includes('1 punti'), 'Tracce 15 min: i punti piu\' vecchi di 15 minuti non si vedono (2 punti, 1 nascosto)');
  check((await p2.textContent('#m-sum')).includes('2 stazioni') && (await p2.textContent('#m-trace-n')).includes('1 stazione'), 'Tracce 15 min: la stazione sentita 18 ore fa sparisce dalla mappa (2 stazioni, 1 nascosta)');
  await p2.selectOption('#m-trace', '3600000'); await p2.waitForTimeout(250);
  check((await p2.textContent('#m-sum')).includes('3 punti'), 'Tracce 1 ora: tornano tutti e tre');
  check(await p2.evaluate(() => localStorage.getItem('mapTrace')) === '3600000', 'la scelta del tempo delle tracce si ricorda');
  await p2.selectOption('#m-trace', '0'); await p2.waitForTimeout(150);
  await p2.click('#m-zbtn'); await p2.waitForSelector('#modal .mi.tasto');
  check(await p2.evaluate(() => { const d = document.querySelector('#modal .mi.tasto'), c = getComputedStyle(d); return /Carica un/.test(d.textContent) && parseFloat(c.borderTopLeftRadius) >= 8 && parseFloat(c.borderTopWidth) >= 1 && c.boxShadow !== 'none' && c.textAlign === 'center'; }), '«Carica un pacchetto dal telefono...» e\' un TASTO come quelli in basso (riquadro, ombra, centrato)');
  if (process.env.VL_SHOT3) await p2.screenshot({ path: process.env.VL_SHOT3 });
  await p2.click('#m-btns button:has-text("Chiudi")');
  await p2.evaluate(() => { window.__viste = window.__viste.filter(v => v !== window.__vistaVecchia); }); await p2.evaluate(() => window.VLCHAT.openMap());
  check((await p2.textContent('#m-leg')).includes('beacon R10') && (await p2.textContent('#m-leg')).includes('IU5HJU') && (await p2.textContent('#m-leg')).includes('solo via nodo'), 'mappa: legenda');
  check((await p2.textContent('#m-sum')).includes('2 stazioni'), 'mappa: due stazioni sentite');
  { const bx2 = await p2.locator('#m-cv').boundingBox();
    await p2.waitForTimeout(250); const a = await p2.evaluate(() => window.VLCHAT.mapXY('IZ5FSN')); await p2.mouse.click(bx2.x + a[0], bx2.y + a[1]); await p2.waitForTimeout(150);
    const t1 = await p2.textContent('#m-info'); check(t1.includes('IZ5FSN') && t1.includes('sentita direttamente') && t1.includes('RSSI -97') && t1.includes('Scrivi a IZ5FSN'), 'toccando una stazione diretta: segnale, qualita\' e «Scrivi»');
    { const c = await p2.locator('#m-cv').boundingBox(); const q = await p2.evaluate(() => window.VLCHAT.mapXY('IZ5FSN'));
      check(await p2.evaluate(() => window.VLCHAT.mapFollow()) === 'IZ5FSN' && Math.abs(q[0] - c.width / 2) < 2 && Math.abs(q[1] - c.height / 2) < 2, 'scelto un nominativo la mappa resta CENTRATA su di lui');
      await p2.click('.mctl button:has-text("+")'); const q2 = await p2.evaluate(() => window.VLCHAT.mapXY('IZ5FSN'));
      check(Math.abs(q2[0] - c.width / 2) < 2 && Math.abs(q2[1] - c.height / 2) < 2, 'con lo zoom + resta centrata');
      await p2.click('.mctl button:has-text("Tutto")'); check(await p2.evaluate(() => window.VLCHAT.mapFollow()) === null, '«Tutto» torna alla vista completa'); }
    { // zoom e spostamento a mano anche senza aver scelto nessuno
      const c2 = await p2.locator('#m-cv').boundingBox(); const e0 = await p2.evaluate(() => window.VLCHAT.mapXY('IZ5FSN')), e1 = await p2.evaluate(() => window.VLCHAT.mapXY('IK5PWR'));
      await p2.click('.mctl button:has-text("+")'); const f1 = await p2.evaluate(() => window.VLCHAT.mapXY('IK5PWR')), g1 = await p2.evaluate(() => window.VLCHAT.mapXY('IZ5FSN'));
      const d0 = Math.hypot(e0[0] - e1[0], e0[1] - e1[1]), d1 = Math.hypot(g1[0] - f1[0], g1[1] - f1[1]);
      check(d1 > d0 * 1.12 && d1 < d0 * 1.27, 'il pulsante + ingrandisce di UN QUARTO di livello (x1,19, non x2) anche senza aver scelto un nominativo (distanza fra due stazioni ' + Math.round(d0) + ' -> ' + Math.round(d1) + ' px)');
      for (let k = 0; k < 3; k++) await p2.click('.mctl button:has-text("+")'); const f2 = await p2.evaluate(() => window.VLCHAT.mapXY('IK5PWR')), g1b = await p2.evaluate(() => window.VLCHAT.mapXY('IZ5FSN')); const d2 = Math.hypot(g1b[0] - f2[0], g1b[1] - f2[1]);
      check(d2 > d0 * 1.8 && d2 < d0 * 2.2, 'quattro volte + fanno un livello intero (x2): ' + Math.round(d0) + ' -> ' + Math.round(d2) + ' px');
      { // PIZZICO IN DIRETTA: due puntatori finti, le dita si allargano a 1,41 e poi a 2 volte la distanza di partenza: lo zoom segue a quarti di livello e alla fine e' x2 (x1,41 a meta')
        const dz = () => p2.evaluate(() => { const a = window.VLCHAT.mapXY('IZ5FSN'), b = window.VLCHAT.mapXY('IK5PWR'); return Math.hypot(a[0] - b[0], a[1] - b[1]); });
        const ev = (t, id, x, y) => p2.evaluate(([t2, id2, x2, y2]) => { document.getElementById('m-cv').dispatchEvent(new PointerEvent(t2, { pointerId: id2, clientX: x2, clientY: y2, bubbles: true, pointerType: 'touch' })); }, [t, id, x, y]);
        const base = await dz(); const cxp = c2.x + c2.width / 2, cyp = c2.y + c2.height / 2;
        await ev('pointerdown', 11, cxp - 50, cyp); await ev('pointerdown', 12, cxp + 50, cyp);
        await ev('pointermove', 12, cxp + 50 * 1.41 * 1 + 20, cyp); await p2.waitForTimeout(100); const meta = await dz();
        await ev('pointermove', 12, cxp + 150, cyp); await p2.waitForTimeout(100); const fine = await dz();
        await ev('pointerup', 12, cxp + 150, cyp); await ev('pointerup', 11, cxp - 50, cyp); await p2.waitForTimeout(100); const dopo = await dz();
        check(meta > base * 1.1 && meta < base * 1.9 && Math.abs(fine / base - 2) < 0.12 && Math.abs(dopo - fine) < 2, 'pizzico in diretta: la mappa segue le dita (x' + (meta / base).toFixed(2) + ' a meta\', x' + (fine / base).toFixed(2) + ' alla fine, e al rilascio resta cosi\')');
        // pizzico verso l'interno (zoom INDIETRO): le dita da 200 a 100 px: la mappa si allarga di un livello (x2)
        const dBefore = await dz(); await ev('pointerdown', 21, cxp - 100, cyp); await ev('pointerdown', 22, cxp + 100, cyp);
        await ev('pointermove', 22, cxp + 50, cyp); await p2.waitForTimeout(80); await ev('pointermove', 21, cxp - 50, cyp); await p2.waitForTimeout(100);
        await ev('pointerup', 22, cxp + 50, cyp); await ev('pointerup', 21, cxp - 50, cyp); await p2.waitForTimeout(100); const dOut = await dz();
        check(Math.abs(dBefore / dOut - 2) < 0.3, 'pizzico verso l\'interno: la mappa si allarga (x' + (dBefore / dOut).toFixed(2) + ', atteso circa x2: le dita da 200 a 100 px)');
      }
      const g1x = await p2.evaluate(() => window.VLCHAT.mapXY('IZ5FSN'));
      await p2.mouse.move(c2.x + c2.width / 2, c2.y + c2.height / 2); await p2.mouse.down(); await p2.mouse.move(c2.x + c2.width / 2 + 70, c2.y + c2.height / 2 + 10, { steps: 5 }); await p2.mouse.up(); await p2.waitForTimeout(150);
      const g2 = await p2.evaluate(() => window.VLCHAT.mapXY('IZ5FSN'));
      check(Math.abs((g2[0] - g1x[0]) - 70) < 6 && Math.abs((g2[1] - g1x[1]) - 10) < 6, 'trascinando con il dito la mappa si sposta (' + Math.round(g2[0] - g1x[0]) + ', ' + Math.round(g2[1] - g1x[1]) + ' px)');
      await p2.click('.mctl button:has-text("Tutto")'); }
    const bx3 = await p2.locator('#m-cv').boundingBox(); check(Math.abs(bx3.height - bx2.height) < 1, 'la mappa non cambia misura quando compaiono i dettagli'); const b = await p2.evaluate(() => window.VLCHAT.mapXY('IK5PWR')); await p2.mouse.click(bx3.x + b[0], bx3.y + b[1]); await p2.waitForTimeout(150);
    const t2 = await p2.textContent('#m-info'); check(t2.includes('IK5PWR') && t2.includes('SOLO via nodo') && t2.includes('collegamento diretto'), 'toccando una stazione sentita solo via nodo: lo dice e avverte del collegamento diretto'); }
  const box = await p2.locator('#m-cv').boundingBox(); await p2.mouse.click(box.x + box.width / 2, box.y + box.height / 2);
  await p2.waitForTimeout(150);
  check((await p2.textContent('#m-info')).length > 10, 'toccando un punto compaiono i dettagli');
  // SFONDO: predefinito la mappa di zona offline; senza pacchetto, Internet se c'e'; Quadrati a scelta o senza rete (decisione 25/12/2026)
  const nQ = tiles.length; await p2.click('#m-mode [data-m=quad]'); await p2.waitForTimeout(300);
  check(await p2.evaluate(() => window.VLCHAT.mapBg()) === 'quad' && tiles.length === nQ, 'scegliendo «Quadrati» nessuna richiesta di rete e fondo a quadrati');
  const locInfo = await p2.evaluate(() => document.getElementById('m-cv').dataset.loc || '');
  check(/^(2|4|6):[A-R]{2}/.test(locInfo), 'Quadrati: scacchiera dei locatori Maidenhead con il locatore scritto in ogni quadrato (livello:primo = ' + locInfo + ')');
  if (process.env.VL_SHOT) await p2.screenshot({ path: process.env.VL_SHOT });                  // per guardare la mappa a quadrati (non e' una prova)
  // INTERNET = copia della mappa del reflector (nodi, stazioni con le tracce, collegamenti), letta dalla parte Android
  const reflReale = process.env.REFL_FILE ? fs.readFileSync(process.env.REFL_FILE, 'utf8') : null;      // per guardare la mappa con il /status.json vero (non e' una prova)
  await p2.evaluate(() => { window.__refl = JSON.stringify({ reflector: { name: 'prova' }, clients: [{ call: 'IU5HJU/N', lat: 43.77, lon: 10.88, freqKhz: 440000, v3: true }, { call: 'OK8GG/N', lat: 50.08, lon: 14.43, freqKhz: 433475, v3: true }, { call: 'IK5OLD', seenS: 3 }], tracks: { OK8GG: [[50.08, 14.42, 60], [50.081, 14.43, 10]], IZ5FSN: [[43.8, 10.9, 20]] }, links: [{ a: 'OK8GG', b: 'IZ5FSN', age: 30, rssi: -80 }] }); });
  if (reflReale) await p2.evaluate(t => { window.__refl = t; }, reflReale);
  await p2.click('#m-mode [data-m=osm]'); await p2.waitForTimeout(500);
  check(await p2.evaluate(() => window.__reflUrl) === 'https://volora.iu5hju.it/status.json', 'Internet: l\'app chiede /status.json all\'indirizzo di partenza del reflector');
  for (let k = 0; k < 20 && !(await p2.evaluate(() => document.getElementById('m-cv').dataset.refl)); k++) await p2.waitForTimeout(150);
  check(await p2.evaluate(() => document.getElementById('m-cv').dataset.refl) === '2:2:1', 'Internet: la mappa disegna i nodi con la posizione (2), le stazioni delle tracce (2) e il collegamento (1)');
  for (let k = 0; k < 20 && !(await p2.textContent('#m-sum')).includes('nodi'); k++) await p2.waitForTimeout(150);
  check((await p2.textContent('#m-sum')) === '2 nodi \u00b7 2 stazioni' && (await p2.textContent('#m-info')).includes('Reflector') && (await p2.textContent('#m-info')).includes('2 nodi \u00b7 2 stazioni') && (await p2.textContent('#m-info')).includes('La tua scheda'), 'Internet: l\'intestazione descrive il reflector (2 nodi, 2 stazioni) e la radio e\' una riga a parte («La tua scheda: ...»)');
  if (process.env.VL_SHOT2) { await p2.click('button:has-text("Tutto")'); await p2.waitForTimeout(400); } if (process.env.VL_SHOT2) await p2.screenshot({ path: process.env.VL_SHOT2 });
  { // ZOOM INDIETRO: con «Internet» si deve poter allargare fino a decine/centinaia di km (prova dell'autore: si fermava a 2 km)
    const mpp = () => p2.evaluate(() => +document.getElementById('m-cv').dataset.mpp);
    const m0 = await mpp(); for (let k = 0; k < 24; k++) await p2.click('.mctl button:has-text("\u2212")'); await p2.waitForTimeout(300); const m1 = await mpp();
    check(m1 / m0 > 40, 'con «Internet» lo zoom indietro arriva lontano (24 tocchi su − = 6 livelli: x' + (m1 / m0).toFixed(0) + ', atteso circa x64)');
  }
  // l'intestazione CAMBIA con la mappa (prova dell'autore: il testo in alto era sempre quello dell'ultima mappa disegnata)
  await p2.click('#m-mode [data-m=quad]'); await p2.waitForTimeout(400);
  check(!(await p2.textContent('#m-info')).includes('Reflector') && /punti/.test(await p2.textContent('#m-sum')), 'Quadrati: l\'intestazione parla della radio (punti trasmessi), non del reflector');
  await p2.click('#m-mode [data-m=osm]'); await p2.waitForTimeout(400);
  check((await p2.textContent('#m-info')).includes('Reflector') && /nodi/.test(await p2.textContent('#m-sum')), 'tornando a Internet l\'intestazione parla di nuovo del reflector');
  await p2.evaluate(() => { localStorage.setItem('reflBase', 'http://esempio.it:8081/mappa/'); });
  check(await p2.evaluate(() => window.VLREFL.statusUrl(localStorage.getItem('reflBase'))) === 'http://esempio.it:8081/status.json', 'l\'indirizzo scritto dall\'utente (con /mappa e barra finale) diventa quello di /status.json');
  await p2.evaluate(() => { localStorage.removeItem('reflBase'); });
  await p2.click('#m-mode [data-m=zona]'); await p2.waitForTimeout(700);
  check(['osm', 'quad'].includes(await p2.evaluate(() => window.VLCHAT.mapBg())) && (await p2.evaluate(() => window.VLCHAT.mapNote())).includes('Nessuna mappa di zona') && tiles.length > 0 && tiles.every(u => /^https:\/\/tile\.openstreetmap\.org\/\d+\/\d+\/\d+\.png$/.test(u)), 'senza pacchetto: provo le tessere da Internet (solo OpenStreetMap), la mappa dice che manca la zona e, se non arrivano, ripiega sui quadrati');
  // carico un pacchetto di zona finto: da li' in poi nessuna richiesta di rete
  require('child_process').execFileSync('python3', [path.join(__dirname, 'make_mbtiles.py'), '/tmp/vl-prova.mbtiles']);
  await p2.setInputFiles('#m-pack', { name: 'zona-prova.mbtiles', mimeType: 'application/octet-stream', buffer: fs.readFileSync('/tmp/vl-prova.mbtiles') });
  await p2.waitForFunction(() => document.getElementById('m-zst').textContent.includes('Zona di prova'), null, { timeout: 15000 });
  const nZ = tiles.length; await p2.waitForTimeout(700);
  check(await p2.evaluate(() => window.VLCHAT.mapBg()) === 'zona' && (await p2.evaluate(() => window.VLCHAT.mapNote())) === '' && tiles.length === nZ, 'con il pacchetto di zona lo sfondo e\' offline: nessuna richiesta di rete nemmeno aprendo la mappa');
  // punto fuori zona: ripiega su Internet, e senza rete sui quadrati
  await p2.click('.mctl button:has-text("Tutto")');
  await p2.evaluate(() => { window.__ptx = [...window.__ptx, (Date.now() - 1000) + ';0;1;450000000;90000000']; }); await p2.evaluate(() => window.VLCHAT.openMap());
  check(await p2.evaluate(() => window.VLCHAT.mapBg()) === 'osm' && (await p2.evaluate(() => window.VLCHAT.mapNote())).includes('Fuori dalla zona'), 'punto fuori zona: sfondo da Internet e la mappa lo dice');
  allowTiles = false; await p2.evaluate(() => { window.__online = false; }); await p2.evaluate(() => window.VLCHAT.openMap()); await p2.waitForTimeout(400);
  check(await p2.evaluate(() => window.VLCHAT.mapBg()) === 'quad' && (await p2.evaluate(() => window.VLCHAT.mapNote())).includes('Fuori dalla zona'), 'fuori zona e senza Internet: quadrati');
  await p2.evaluate(() => { window.__online = true; window.__ptx = window.__ptx.slice(0, 3); });
  await p2.click('#s-map .nav [data-tab=chat]'); await p2.waitForSelector('#s-list.on');
  await p2.click('#s-list .nav [data-tab=media]'); await p2.waitForSelector('#s-files.on #f-grid .ft');
  check(await p2.locator('#f-grid .ft img').count() >= 1 && (await p2.textContent('#f-sum')).includes('immagin'), 'la scheda File e immagini mostra le immagini di tutte le chat con il riepilogo');
  check((await p2.locator('#f-grid .ft .who').first().textContent()).length > 0, 'ogni miniatura porta il nominativo');
  await p2.click('.fbar [data-f=file]'); await p2.waitForTimeout(150);
  check(await p2.locator('#f-grid .ft img').count() === 0, 'il filtro File nasconde le immagini');
  await p2.click('.fbar [data-f=image]'); await p2.waitForTimeout(150);
  await p2.locator('#f-grid .ft').first().click(); await p2.waitForSelector('#s-zoom.on');
  await p2.click('#z-back'); await p2.waitForSelector('#s-files.on');
  await p2.click('#s-files .nav [data-tab=chat]'); await p2.waitForSelector('#s-list.on');
  // jpeg_info.js rilegge i livelli di un JPEG progressivo fatto dall'app (serve all'inoltro delle immagini ricevute)
  const jv = await p2.evaluate(async () => {
    const c = document.createElement('canvas'); c.width = 200; c.height = 150; const x = c.getContext('2d'); for (let i = 0; i < 30; i++) { x.fillStyle = 'hsl(' + (i * 12) + ',70%,50%)'; x.fillRect(i * 7, (i * 29) % 120, 60, 40); }
    const blob = await new Promise(r => c.toBlob(r, 'image/jpeg', 0.7)); const pr = window.JpegProg.transcode(new Uint8Array(await blob.arrayBuffer())); const rd = window.JpegInfo.read(pr.data);
    return { a: pr.ends, b: rd.ends, w: rd.w, h: rd.h };
  });
  check(JSON.stringify(jv.a) === JSON.stringify(jv.b) && jv.w === 200 && jv.h === 150, 'JpegInfo rilegge larghezza, altezza e i 3 livelli di un JPEG progressivo (' + jv.b.join(',') + ')');
  // inoltro: dal menu del messaggio si rimanda l'immagine ad un'altra stazione, tale e quale (stessi livelli)
  await p2.click('#list .it:has-text("IZ5FSN")'); await p2.waitForSelector('#s-chat.on #msgs .pic'); await p2.evaluate(() => { window.__inv = null; });
  await p2.locator('#msgs .b:has(.pic)').last().dispatchEvent('contextmenu');
  await p2.click('#modal .mi:has-text("Inoltra")'); await p2.waitForSelector('#m-body input');
  await p2.fill('#m-body input', 'ik5pwr'); await p2.click('#m-btns button:has-text("Inoltra")');
  await p2.waitForFunction(() => window.__inv && window.__inv.kind === 2, null, { timeout: 8000 });
  const fi = await p2.evaluate(() => window.__inv);
  check(fi.dest === 'IK5PWR' && fi.ends.length === 3 && fi.w === 320 && fi.h === 240, 'inoltro: l\'immagine parte verso IK5PWR con i 3 livelli e la stessa dimensione (' + fi.w + 'x' + fi.h + ')');
  await p2.waitForTimeout(500);
  try { await p2.waitForSelector('#m-title:has-text("Immagine inviata")', { timeout: 4000 }); await p2.click('#m-btns button:has-text("Resto in Dati")'); } catch (e) { /* nessuna domanda */ }
  await p2.click('#back'); await p2.waitForSelector('#s-list.on'); await p2.click('#list .it:has-text("IK5PWR")'); await p2.waitForSelector('#s-chat.on');
  check((await p2.textContent('#msgs')).includes('inoltrato'), 'la bolla inoltrata porta l\'etichetta «inoltrato»');
  await p2.click('#back'); await p2.waitForSelector('#s-list.on');
  // la radio nella bolla (mockup C): riga con gradino, dettaglio al tocco
  await p2.click('#list .it:has-text("IZ5FSN")'); await p2.waitForSelector('#s-chat.on'); await p2.waitForSelector('#msgs .rl');
  await p2.waitForTimeout(500);
  check(await p2.evaluate(() => { const b = document.getElementById('msgs'); return b.scrollHeight - b.scrollTop - b.clientHeight < 5; }), 'aperta la chat si resta in fondo: l\'ultima bolla e la riga radio si vedono intere');
  const rl = await p2.locator('#msgs .rl').last().textContent();
  check(/R1/.test(rl) && /FSK 100 kbit/.test(rl) && /dettaglio/.test(rl), 'la bolla porta la riga radio con il gradino finale R1 FSK (' + rl.replace(/\s+/g, ' ').trim() + ')');
  await p2.locator('#msgs .rl').last().click(); await p2.waitForSelector('#m-body .rtab');
  const dt = await p2.textContent('#m-body');
  check(/Avviso a R5/.test(dt) && /Avviso concluso/.test(dt) && /Cerco il destinatario/.test(dt) && /8 su 8 ricevute.*regge/.test(dt) && /Invio a R7 LoRa/.test(dt) && /Consegnato/.test(dt), 'toccando la riga si apre il dettaglio con le fasi della negoziazione');
  await p2.click('#m-btns button:has-text("Chiudi")'); await p2.click('#back'); await p2.waitForSelector('#s-list.on');
  await p2.click('#menu'); await p2.click('#modal .mi:has-text("Esci dall\'app")'); await p2.waitForTimeout(150);
  check(await p2.evaluate(() => window.__esci === true), 'la voce «Esci dall\'app» chiama il plugin');
  await p2.click('#menu'); await p2.click('#modal .mi:has-text("Scheda Bluetooth")');
  await p2.click('#m-btns button:has-text("Scollega")'); await p2.waitForFunction(() => document.getElementById('conn-t').textContent.includes('non collegata'));
  check(true, 'Scollega riporta la barra a «non collegata»');
  // LA MAPPA SI VEDE SEMPRE, anche senza punti e senza GPS (richiesta dell'autore 25/12/2026): centrata sul GPS, sul locatore, sull'ultimo punto noto o sull'Italia, con la scritta che dice perche'
  await p2.evaluate(() => { window.__salva = { ptx: window.__ptx, viste: window.__viste }; window.__ptx = []; window.__viste = []; window.__rx({ lat: null, lon: null, posLoc: '' }); });
  await p2.evaluate(() => { document.querySelector('#m-mode [data-m=quad]').click(); }); await p2.evaluate(() => window.VLCHAT.openMap()); await p2.waitForTimeout(300); await p2.selectOption('#m-trace', '900000'); await p2.waitForTimeout(300);
  check((await p2.evaluate(() => window.VLCHAT.mapNote())).includes('accendi il GPS') && await p2.evaluate(() => document.getElementById('m-cv').dataset.loc.length > 2), 'senza punti e senza GPS la mappa a quadrati SI VEDE (Italia) e dice di accendere il GPS');
  await p2.evaluate(() => { window.__rx({ posLoc: 'JN53ml' }); }); await p2.evaluate(() => window.VLCHAT.openMap()); await p2.waitForTimeout(400);
  check((await p2.evaluate(() => window.VLCHAT.mapNote())).includes('JN53ML') && /^6:JN53/.test(await p2.evaluate(() => document.getElementById('m-cv').dataset.loc)), 'senza GPS ma con il locatore la mappa e\' centrata li\' (quadrati a 6 caratteri JN53..)');
  await p2.evaluate(() => { window.__rx({ posLoc: '', lat: 43.8, lon: 10.9, latEtaS: 3 }); }); await p2.evaluate(() => window.VLCHAT.openMap()); await p2.waitForTimeout(400);
  check(!(await p2.evaluate(() => window.VLCHAT.mapNote())).includes('GPS') && /^6:JN53/.test(await p2.evaluate(() => document.getElementById('m-cv').dataset.loc)), 'con il GPS del telefono e nessun punto la mappa e\' centrata su di te (quadrati a 6 caratteri, nessun avviso)');
  if (process.env.VL_SHOT4) await p2.screenshot({ path: process.env.VL_SHOT4 });
  await p2.evaluate(() => { window.__ptx = window.__salva.ptx; window.__viste = window.__salva.viste; }); await p2.selectOption('#m-trace', '0');
  // AVVIO con la mappa «Internet» gia' scelta (errore della v48-v51: all'avvio chiamava la lettura del reflector prima che esistesse il plugin e l'app restava BIANCA: nessuna chat, nessuna versione)
  for (const modo of ['osm', 'quad', 'zona']) {
    await p2.evaluate(m => { localStorage.setItem('mapMode', m); localStorage.setItem('mapTrace', m === 'osm' ? '900000' : m === 'quad' ? '21600000' : '0'); }, modo);
    await p2.reload();
    await p2.waitForFunction(() => document.getElementById('ver').textContent.length > 0, null, { timeout: 8000 }).catch(() => {});
    check((await p2.textContent('#ver')).length > 0 && (await p2.textContent('#mem')) !== 'memoria: -', 'avvio con la mappa «' + modo + '» gia\' scelta: l\'app parte (versione e memoria mostrate)');
  }
  // «Prova: solo via nodo» (27/12/2026): AVVIO con l'impostazione gia' salvata (regola: ogni impostazione salvata ha la sua prova di avvio), banner di avviso e voce di menu
  await p2.evaluate(() => { localStorage.setItem('vl_solo_nodo', '1'); localStorage.setItem('mapMode', 'zona'); });
  await p2.reload(); await p2.waitForFunction(() => document.getElementById('ver').textContent.length > 0, null, { timeout: 8000 }).catch(() => {});
  check((await p2.textContent('#ver')).length > 0 && (await p2.textContent('.banner')).includes('PROVA: ignoro i messaggi via nodo'), 'avvio con «solo via nodo» gia\' acceso: l\'app parte e il banner avverte «PROVA»');
  await p2.click('#menu'); await p2.waitForTimeout(300); check((await p2.textContent('#modal')).includes('Prova: solo via nodo (ACCESO)'), 'il menu mostra «Prova: solo via nodo (ACCESO)»');
  await p2.click('#modal .mi:has-text("solo via nodo")'); await p2.waitForTimeout(200);
  check((await p2.textContent('.banner')).includes('IN SVILUPPO') && await p2.evaluate(() => localStorage.getItem('vl_solo_nodo')) === '0', 'toccando la voce lo si spegne e il banner torna normale');
  await p2.close();

  check(net.length === 0, 'NESSUNA richiesta di rete tentata' + (net.length ? ': ' + net.join(' | ') : ''));
  check(errs.length === 0, 'nessun errore nella pagina' + (errs.length ? ': ' + errs.join(' | ') : ''));
  await browser.close();
  console.log(fails ? 'FALLITE: ' + fails : 'VoLoRa Chat senza Internet: tutte le prove passate'); process.exit(fails ? 1 : 0);
})();
