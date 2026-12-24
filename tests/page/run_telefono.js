// Prova della pagina del telefono (site/telefono.html) con una SCHEDA FINTA che parla il protocollo di docs/ble-telefono.md (Web Bluetooth simulato).
//   node tests/page/run_telefono.js <cartella-del-sito>
const { chromium } = require('playwright');
const http = require('http');
const fs = require('fs');
const path = require('path');
let site = path.resolve(process.argv[2] || '_site');
// La pagina del telefono non e' piu' pubblicata (25/12/2026: nel sito c'e' solo un rimando alla Home): serve ancora alla vecchia app e a queste prove, quindi si prende dal repository.
try { if (/http-equiv="refresh"/.test(require('fs').readFileSync(path.join(site, 'telefono.html'), 'utf8'))) site = path.resolve(__dirname, '..', '..', 'site'); } catch (e) { /* si usa la cartella data */ }
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };

// La scheda finta: un modello in JavaScript del ponte BleBridge (tools/ble_bridge.py), con Web Bluetooth simulato.
const MOCK = require('./mock_board.js');

(async () => {
  const server = http.createServer((req, res) => {
    const p = path.join(site, decodeURIComponent(req.url.split('?')[0]));
    if (!p.startsWith(site) || !fs.existsSync(p) || fs.statSync(p).isDirectory()) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': p.endsWith('.js') ? 'text/javascript' : p.endsWith('.css') ? 'text/css' : p.endsWith('.png') ? 'image/png' : 'text/html' }); fs.createReadStream(p).pipe(res);
  }).listen(0);
  const port = server.address().port;
  const browser = await chromium.launch(process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {});
  for (const scheme of ['light', 'dark']) {
    const ctx = await browser.newContext({ viewport: { width: 390, height: 900 }, colorScheme: scheme });
    const page = await ctx.newPage();
    const errors = [];
    page.on('pageerror', e => errors.push(String(e)));
    await page.addInitScript(MOCK);
    await page.addInitScript(() => { window.__notifiche = []; window.__notifica = (t, x) => window.__notifiche.push([t, x]); });      // la notifica del sistema dell'app (qui solo registrata)
    await page.goto(`http://127.0.0.1:${port}/telefono.html`);
    await page.evaluate(() => { window.__suoni = []; const o = window.suona; window.suona = t => { window.__suoni.push(t); o(t); }; });      // i suoni (qui solo registrati)
    check(!(await page.evaluate(() => document.body.classList.contains('expert'))) && await page.isHidden('#sysopsec'), `[${scheme}] di base l'app e' in modo base (il Sysop non si vede)`);
    await page.click('#m_exp');                                       // le prove che seguono usano anche il Sysop e il registro: modo esperto (il modo base si prova piu' sotto)
    const B = () => page.evaluate(() => { const b = window.__board; return { pos: b.pos, done: b.done.map(d => ({ ...d, data: Array.from(d.data) })), writes: b.writes, maxWrite: b.maxWrite, resumed: b.resumed, log: b.log, requestCount: b.requestCount, filters: b.filters, rxAck: b.rxAck }; });
    const wait = (cond, ms = 6000) => page.waitForFunction(cond, null, { timeout: ms }).then(() => true, () => false);
    check(await page.isHidden('#nobt') && await page.isDisabled('#invia'), `[${scheme}] con il Bluetooth disponibile: nessun avviso, Invia spento`);

    // collegamento e INFO
    await page.click('#connetti');
    check(await wait(() => window.__tel.info && window.__tel.info.chip === 'SX1278'), `[${scheme}] collegata: la scheda risponde con INFO`);
    let b = await B();
    check(b.filters && b.filters.filters[0].services[0] === 'c49a1433-9f1b-4af8-9826-951953e47edb', `[${scheme}] la pagina cerca il servizio con l'UUID della specifica`);
    check((await page.textContent('#info')).includes('IU5HJU') && !(await page.textContent('#info')).includes('non nota'), `[${scheme}] la pagina mostra chip e nominativo, senza l'avviso inutile «posizione non nota»`);
    check(await wait(() => !/al collegamento la chiedo/.test(document.getElementById('pos').textContent), 3000), `[${scheme}] alla connessione la pagina chiede da sola la posizione al GPS del telefono (passi 1 e 2 uniti)`);

    // ora UTC dal telefono alla scheda (C_TIME)
    check(await wait(() => (window.__board.timeCmds || []).length >= 1), `[${scheme}] alla connessione la pagina manda l'ora UTC alla scheda (C_TIME)`);
    const tc = await page.evaluate(() => window.__board.timeCmds[0]);
    const tms = tc.slice(1, 7).reduce((a, x) => a * 256 + x, 0);
    check(tc.length === 10 && tc[0] === 3 && tc[7] === 1 && tc[8] === 0 && tc[9] === 0 && Math.abs(tms - Date.now()) < 60000, `[${scheme}] C_TIME: 10 byte, millisecondi Unix a 48 bit vicini a ora, sorgente 1 (sistema), incertezza 0 (valore di partenza)`);
    check(await wait(() => document.getElementById('log') && /orologio della scheda: ora aggiornata, sorgente ora di sistema del telefono, incertezza 100 ms/.test(document.body.innerText)), `[${scheme}] la pagina mostra nel registro la risposta della scheda sull'orologio`);

    // testi predeterminati: tolti dall'app (08/12/2026); un testo arrivato dalla radio resta nel registro
    check(await page.locator('#presets').count() === 0, `[${scheme}] la sezione dei testi predeterminati non c'e' piu'`);
    await page.evaluate(() => { const t = new TextEncoder(); const call = Array.from(t.encode('IK5XYZ')), txt = Array.from(t.encode('Sono arrivato')), pos = [0, ...Array.from(t.encode('JN53ab'))]; window.__board.ev(0x8D, 0xB4, 7, call.length, call, pos, 9, txt.length, txt); });
    check(await wait(() => /testo da IK5XYZ \(JN53ab\), RSSI -76 dBm, SNR 7 dB: Sono arrivato/.test(document.getElementById('log').textContent)), `[${scheme}] un testo arrivato dalla radio compare nel registro con nominativo, posizione, RSSI e SNR`);
    // Sysop nell'app (03/12/2026): il telefono firma il comando V2 (site/sysop.js), la scheda lo trasmette (C_SYSOP_TX), la risposta firmata si verifica nel telefono (E_SYSOP_RX)
    {
      const Sysop = require('../../site/sysop.js');
      const vet = fs.readFileSync(path.join(__dirname, '../sysop/vettori.txt'), 'utf8').split('\n').filter(Boolean);
      const rpls = vet.filter(l => l.startsWith('RPL ')).map(l => { const [a, b] = l.split(' = '); const f = a.split(' '); return { key: f[2], code: +f[4], result: +f[5], counter: +f[6], wire: b.split(' ')[0] }; });
      const good = rpls.find(r => r.result === 0), low = rpls.find(r => r.result === 4);
      check(await page.isVisible('#sysopsec'), `[${scheme}] la sezione Sysop c'e'`);
      await page.fill('#syscall', 'IU5HJU');
      await page.fill('#syskey', 'zz');
      await page.click('#syskeysave');
      check(/non valida/.test(await page.textContent('#sysstat')), `[${scheme}] una chiave non valida non si salva`);
      await page.click('#syskeynew');
      const k = await page.inputValue('#syskey');
      check(/^[0-9a-f]{32}$/.test(k) && await page.evaluate(() => localStorage.getItem('vl3.sysop.chiave')) === k, `[${scheme}] chiave nuova: 32 caratteri esadecimali, salvata nel telefono`);
      await page.fill('#syskey', good.key);
      await page.fill('#syscall', 'IU5HJU');
      await page.click('#syskeysave');
      await page.evaluate(() => localStorage.setItem('vl3.sysop.contatore', '0'));
      await page.selectOption('#syscmd', '4');
      await page.fill('#sysparam', '30');
      await page.click('#syssend');
      check(await wait(() => (window.__board.sysopTxCount || 0) >= 1), `[${scheme}] Invia: la scheda riceve il comando firmato (C_SYSOP_TX)`);
      const sent = await page.evaluate(() => window.__board.sysopTx);
      const exp = await Sysop.buildCommand({ call: 'IU5HJU', keyHex: good.key, session: 1, code: 4, param: 30, counter: 1 });
      check(Buffer.from(sent).equals(Buffer.from(exp)), `[${scheme}] il pacchetto e' quello che firma la v2 (SPEGNI A TEMPO 30 min, contatore 1)`);
      check(await wait(() => /trasmesso \(due copie\)/.test(document.getElementById('sysstat').textContent)) && await page.evaluate(() => localStorage.getItem('vl3.sysop.contatore')) === '1', `[${scheme}] E_SYSOP esito 1: trasmesso, contatore salvato`);
      const hexb = h => Array.from(Buffer.from(h, 'hex'));
      await page.evaluate(w => window.__board.ev(0x91, 0xA6, 6, w), hexb(good.wire));
      check(await wait(() => /IZ0RPT: eseguito/.test(document.getElementById('sysreply').textContent) && /RSSI -90 dBm/.test(document.getElementById('sysreply').textContent)), `[${scheme}] la risposta firmata si verifica nel telefono e si mostra`);
      const wrongKey = rpls.find(r => r.key !== good.key);
      await page.evaluate(w => window.__board.ev(0x91, 0xA6, 6, w), hexb(wrongKey.wire));
      check(await wait(() => /firma non torna/.test(document.getElementById('sysreply').textContent)), `[${scheme}] una risposta firmata con un'altra chiave e' rifiutata`);
      // contatore troppo basso: la risposta porta l'ultimo accettato, il telefono si risincronizza e rimanda una volta
      await page.fill('#syskey', low.key); await page.click('#syskeysave');
      await page.evaluate(() => localStorage.setItem('vl3.sysop.contatore', '0'));
      await page.selectOption('#syscmd', '1');
      const before = await page.evaluate(() => window.__board.sysopTxCount);
      await page.click('#syssend');
      await page.waitForFunction(n => window.__board.sysopTxCount === n + 1, before);
      await page.evaluate(w => window.__board.ev(0x91, 0xA6, 6, w), hexb(low.wire));
      check(await page.waitForFunction(n => window.__board.sysopTxCount === n + 2, before).then(() => true, () => false), `[${scheme}] risposta 'contatore basso': il telefono rimanda il comando una volta`);
      const re = await page.evaluate(() => window.__board.sysopTx);
      const exp2 = await Sysop.buildCommand({ call: 'IU5HJU', keyHex: low.key, session: Sysop.nextSession(low.counter + 1), code: 1, param: 0, counter: low.counter + 1 });
      check(Buffer.from(re).equals(Buffer.from(exp2)), `[${scheme}] il comando rimandato porta il contatore ${low.counter + 1} (ultimo accettato + 1)`);
      await page.evaluate(() => { window.__board.sysopEsito = 254; });
      await page.click('#syssend');
      check(await wait(() => /non ha la voce V2/.test(document.getElementById('sysstat').textContent)), `[${scheme}] firmware senza voce: la pagina lo dice`);
      await page.evaluate(() => { window.__board.sysopEsito = 1; });
    }
    // registro della scheda via Bluetooth (C_LOG, E_LOG a pezzi): 03/12/2026, al posto della pagina /log del Wi-Fi
    check(await page.isVisible('#regscheda'), `[${scheme}] collegati: il pulsante del registro della scheda compare`);
    await page.click('#regbtn');
    check(await wait(() => document.getElementById('regtxt').textContent.includes('riga uno') && document.getElementById('regtxt').textContent.includes('riga due')), `[${scheme}] il registro arriva a pezzi (E_LOG) e viene ricomposto`);
    check(await page.evaluate(() => window.__board.logReqs >= 1), `[${scheme}] la pagina ha mandato C_LOG`);
    // impostazioni dall'app (C_CMD / E_CMD, 05/12/2026): nominativo, modo, potenza, frequenza; modo base e modo esperto
    check(await wait(() => !document.getElementById('impost').hidden && window.__board.cmds && window.__board.cmds.includes('CFG')), `[${scheme}] al collegamento la pagina chiede le impostazioni (CFG) e mostra il riquadro`);
    check(await page.isHidden('#callwarn'), `[${scheme}] con il nominativo gia' impostato niente avviso`);
    await page.evaluate(() => { window.__board.cfg.call = '-'; return window.loadCfg(); });          // scheda appena installata: senza nominativo
    check(await page.isVisible('#callwarn') && (await page.inputValue('#s_call')) === '', `[${scheme}] scheda appena installata, senza nominativo: avviso e campo vuoto`);
    await page.click('#m_base');
    check(await page.isHidden('#s_exp') && await page.isHidden('#sysopsec'), `[${scheme}] modo base: niente impostazioni da esperto ne' Sysop`);
    check(await page.evaluate(() => [...document.querySelectorAll('.hint:not(.st)')].every(e => getComputedStyle(e).display === 'none')), `[${scheme}] modo base: le descrizioni lunghe non si vedono`);
    await page.fill('#s_call', 'iu5hju');
    await page.click('#s_callb');
    check(await wait(() => window.__board.cmds.includes('CALL IU5HJU')), `[${scheme}] «Imposta» manda CALL IU5HJU (maiuscolo)`);
    check(await wait(() => document.getElementById('callwarn').hidden && /IU5HJU/.test(document.getElementById('info').textContent)), `[${scheme}] dopo l'impostazione l'avviso sparisce e le impostazioni si rileggono`);
    check(await page.isVisible('#s_msg') && /IU5HJU/.test(await page.textContent('#s_msg')), `[${scheme}] la risposta della scheda si vede`);
    await page.fill('#s_call', 'XX');
    await page.click('#s_callb');
    check(/da 3 a 8/.test(await page.textContent('#s_msg')), `[${scheme}] nominativo troppo corto: rifiutato dalla pagina`);
    check(await page.evaluate(() => [...document.querySelectorAll('#s_pow option')].map(o => o.value).join()) === '17,14,10,7,5,2', `[${scheme}] potenza: le scelte della radio (17, 14, 10, 7, 5, 2 dBm)`);
    await page.selectOption('#s_pow', '5'); await page.click('#s_powb');
    check(await wait(() => window.__board.cmds.includes('POWER 5')), `[${scheme}] la potenza scelta va alla scheda`);
    await page.fill('#s_freq', '433,600'); await page.click('#s_freqb');
    check(await wait(() => window.__board.cmds.includes('FREQ 433.600')), `[${scheme}] frequenza (la virgola diventa punto)`);
    page.once('dialog', d => d.accept());
    await page.click('#s_m1');
    check(await wait(() => window.__board.cmds.includes('MODO VSTD')), `[${scheme}] cambio di modo: chiede conferma e manda MODO VSTD (voce standard)`);
    await page.evaluate(() => window.loadCfg());                       // la scheda si riavvia: al ricollegamento la pagina rilegge le impostazioni
    check(await wait(() => document.getElementById('s_m1').classList.contains('on')), `[${scheme}] il modo in uso e' evidenziato`);
    page.once('dialog', d => d.dismiss());
    await page.click('#s_m0');
    await page.waitForTimeout(150);
    check(!(await page.evaluate(() => window.__board.cmds)).includes('MODO DATI'), `[${scheme}] conferma rifiutata: nessun cambio di modo`);
    // modo esperto
    await page.click('#m_exp');
    check(await page.isVisible('#s_exp') && await page.isVisible('#sysopsec') && await page.evaluate(() => document.body.classList.contains('expert')), `[${scheme}] modo esperto: impostazioni da esperto e Sysop visibili`);
    check(await page.evaluate(() => localStorage.getItem('vl3.expert')) === '1', `[${scheme}] il modo dell'app si ricorda`);
    await page.fill('#x_VOL', '7'); await page.click('button[data-x="VOL"]');
    check(await wait(() => window.__board.cmds.includes('VOL 7')), `[${scheme}] esperto: VOL dal campo`);
    // verifica audio (08/12/2026): fondo, microfono, toni con la radio, Codec2
    await page.evaluate(() => { window.__telFast = true; });
    await page.click('#a_floor');
    check(await wait(() => window.__board.cmds.includes('MICMIS') && window.__board.cmds.includes('VMIC -61')), `[${scheme}] misura del fondo: MICMIS e poi VMIC -61 (il fondo misurato)`);
    check(await wait(() => /salvato \(VMIC -61\)/.test(document.getElementById('a_out').textContent)), `[${scheme}] il fondo misurato e' mostrato e salvato`);
    await wait(() => !document.getElementById('a_mic').disabled);
    await page.evaluate(() => { window.__board.micCalls = 0; });           // la prova del microfono riparte dal silenzio
    await page.click('#a_mic');
    check(await wait(() => /Il microfono sente: la voce sta \+?31 dB/.test(document.getElementById('a_out').textContent)), `[${scheme}] prova del microfono: silenzio e voce, 31 dB di differenza`);
    await page.click('#a_tones');
    check(await wait(() => /nessun rientro di RF/.test(document.getElementById('a_out').textContent) && /1000 Hz: \+45\.0 dB, sentito/.test(document.getElementById('a_out').textContent)), `[${scheme}] toni: sentiti e nessun rientro di RF`);
    await wait(() => !document.getElementById('a_tones').disabled);
    await page.evaluate(() => { window.__board.rfIngress = true; });
    await page.click('#a_tones');
    check(await wait(() => /la radiofrequenza rientra nel microfono/.test(document.getElementById('a_out').textContent)), `[${scheme}] toni: con la RF che rientra la pagina lo dice`);
    await wait(() => !document.getElementById('a_codec').disabled);
    await page.click('#a_codec');
    check(await wait(() => /dopo Codec2 -30\.0 dBFS/.test(document.getElementById('a_out').textContent) && /codifica 12\.0 ms, decodifica 8\.0 ms/.test(document.getElementById('a_out').textContent)), `[${scheme}] prova del Codec2: livelli e tempi per frame`);
    // il nominativo cambiato riavvia la scheda: la risposta arriva, la pagina NON rilegge CFG (darebbe «nessuna risposta»), il collegamento cade e si rifa' da solo
    await page.evaluate(() => { window.__board.dropOnRestart = true; window.__board.restartOnCall = true; });                       // qui la scheda, riavviandosi, fa cadere il collegamento come quella vera
    await page.fill('#s_call', 'IK5XYZ'); await page.click('#s_callb');
    check(await wait(() => /la scheda si riavvia per annunciare il nuovo nome Bluetooth/.test(document.getElementById('s_msg').textContent)), `[${scheme}] nominativo cambiato: la pagina dice che la scheda si riavvia, senza errori`);
    check(!/Non riuscito|nessuna risposta/.test(await page.textContent('#s_msg')), `[${scheme}] nessun errore «nessuna risposta» dopo il riavvio`);
    check(await wait(() => window.__board.restartCount === 1 && window.__tel.connected && /ripartita/.test(document.getElementById('s_msg').textContent)), `[${scheme}] il collegamento si rifa' da solo e le impostazioni si rileggono (la scheda e' ripartita)`);
    await page.evaluate(() => { window.__board.dropOnRestart = false; window.__board.restartOnCall = false; });
    // fra le due voci non si riavvia: nessuna conferma
    await page.evaluate(() => { window.__board.cfg.mode = 1; return window.loadCfg(); });
    await page.click('#s_m2');
    check(await wait(() => window.__board.cmds.includes('MODO VDIR')), `[${scheme}] da Voce standard a Voce diretta: subito, senza conferma di riavvio`);
    // ricerca automatica (11/12/2026): in voce diretta la pagina elenca le stazioni trovate dalla scheda, con un tasto Chiama ciascuna
    await page.evaluate(() => { window.__board.found = [{ call: 'IK5PWR', info: 'JN53ml 4,6km -95dBm', ago: 3 }, { call: 'IZ5FSN', info: 'JN54aa 12km -110dBm', ago: 8 }]; window.__board.cfg.mode = 2; window.__tel.foundAt = 0; return window.loadCfg(); });
    check(await wait(() => document.querySelectorAll('#s_found button').length === 2), `[${scheme}] voce diretta: le due stazioni trovate sono nell'elenco`);
    check(/IK5PWR/.test(await page.textContent('#s_found')) && /★/.test(await page.textContent('#s_found')) && /-95dBm/.test(await page.textContent('#s_found')), `[${scheme}] elenco: nominativo, distanza, livello e la scelta della scheda (stella)`);
    await page.click('#s_found button[data-call="IZ5FSN"]');
    check(await wait(() => window.__board.cmds.includes('VCALL IZ5FSN')), `[${scheme}] «Chiama» su una stazione dell'elenco: VCALL IZ5FSN`);
    await page.evaluate(() => { window.__board.found = []; window.__tel.foundAt = 0; return window.loadCfg(); });
    check(await wait(() => /nessuna stazione sentita/.test(document.getElementById('s_found').textContent)), `[${scheme}] senza stazioni: dice che sta cercando`);
    await page.evaluate(() => { window.__board.cfg.mode = 1; return window.loadCfg(); });
    check(await page.isHidden('#s_foundrow'), `[${scheme}] in voce standard l'elenco non c'e'`);
    // voce via rete (09/12/2026): il mobile decide se il nodo porta la sua voce anche in rete (di partenza si') o solo in radio, come NET per gli invii
    check(await page.isVisible('#s_vrerow') && /anche in rete/.test(await page.textContent('#s_vrete')), `[${scheme}] voce via rete: acceso di partenza`);
    await page.click('#s_vrete');
    check(await wait(() => window.__board.cmds.includes('VRETE OFF')), `[${scheme}] un tocco: VRETE OFF (solo radio)`);
    check(await wait(() => /solo radio/.test(document.getElementById('s_vrete').textContent)), `[${scheme}] la pagina rilegge: solo radio`);
    await page.click('#s_vrete');
    check(await wait(() => window.__board.cmds.includes('VRETE ON')), `[${scheme}] e un altro tocco: VRETE ON`);
    await page.click('#s_beacon');
    check(await wait(() => window.__board.cmds.includes('BEACON ON')), `[${scheme}] esperto: BEACON ON`);
    await page.fill('#s_line', 'STATO'); await page.click('#s_send');
    check(await wait(() => window.__board.cmds.includes('STATO') && /OK STATO/.test(document.getElementById('s_out').textContent)), `[${scheme}] comando libero: STATO e la risposta nel riquadro`);
    await page.evaluate(() => { window.__board.cfg.mode = 0; return window.loadCfg(); });                // fine delle prove sulle impostazioni: la scheda torna in modo Dati (dalla 14/12/2026 con la scheda in Voce «Invia» la porta ai Dati)
    await page.click('button[data-c="?"]');
    check(await wait(() => /comandi:/.test(document.getElementById('s_out').textContent)), `[${scheme}] «Elenco dei comandi»`);

    // stato della radio (E_RADIO, 03/12/2026): voce / dati V3 dai firmware con la voce
    check(await page.isHidden('#radiostato'), `[${scheme}] senza E_RADIO (firmware senza voce) la riga della radio non compare`);
    await page.evaluate(() => window.__board.ev(0x8E, 1, 0, 0));
    check(await wait(() => /modo VOCE \(Modo Standard\)/.test(document.getElementById('radiostato').textContent) && /immagini non disponibili/.test(document.getElementById('radiostato').textContent)), `[${scheme}] E_RADIO voce: la pagina dice che e' in modo Voce e che le immagini non ci sono`);
    await page.evaluate(() => window.__board.ev(0x8E, 1, 1, 1));
    check(await wait(() => /diretta standard/.test(document.getElementById('radiostato').textContent) && /in uso ora/.test(document.getElementById('radiostato').textContent)), `[${scheme}] E_RADIO voce occupata, diretta standard`);
    await page.evaluate(() => window.__board.ev(0x8E, 2, 0, 0));
    check(await wait(() => /radio è sul canale dati/.test(document.getElementById('radiostato').textContent)), `[${scheme}] E_RADIO modo Voce con radio sui dati`);

    // app Android: l'ora del fix GPS con la sua eta' (plugin nativo) viene mandata come sorgente 2, dopo quella di sistema
    const n0 = await page.evaluate(() => window.__board.timeCmds.length);
    await page.evaluate(() => { window.__gpsTime = async () => ({ utcMs: Date.now() - 1000, ageMs: 1234 }); });
    await page.evaluate(() => window.sendTime());
    check(await wait('window.__board.timeCmds.length >= ' + (n0 + 2), 3000) && n0 >= 1, `[${scheme}] con il plugin dell'app: ora di sistema (sorgente 1) e poi ora del fix GPS (sorgente 2)`);
    const tg = await page.evaluate(n => window.__board.timeCmds[n + 1], n0);
    const gms = tg.slice(1, 7).reduce((a, x) => a * 256 + x, 0);
    check(tg[0] === 3 && tg[7] === 2 && Math.abs(gms - (Date.now() + 234)) < 5000, `[${scheme}] C_TIME dal GPS: utc + eta' del fix, sorgente 2`);
    await page.evaluate(() => { window.__gpsTime = async () => { throw new Error('nessun fix GPS entro 10 secondi'); }; });
    await page.evaluate(() => window.sendTime());
    check(await wait(() => /ora del GPS del telefono non disponibile: nessun fix GPS entro 10 secondi/.test(document.body.innerText), 3000) && await page.evaluate(n => window.__board.timeCmds.length === n + 3, n0), `[${scheme}] senza fix GPS: la pagina manda l'ora di sistema e lo scrive nel registro`);
    await page.evaluate(() => { delete window.__gpsTime; });

    // senza posizione: la pagina non parte
    await page.fill('#testo', 'Ciao dal telefono, qui IU5HJU');
    await page.click('#invia');
    check((await page.textContent('#inviomsg')).includes('posizione'), `[${scheme}] senza posizione la pagina non invia e lo dice`);
    // locatore non valido e valido
    await page.fill('#loc', 'ZZ99'); await page.click('#usaloc');
    check((await page.textContent('#pos')).includes('non valido'), `[${scheme}] locatore non valido: errore`);
    await page.fill('#loc', 'jn53ab'); await page.click('#usaloc');
    check(await wait(() => window.__board.pos) && (await page.textContent('#pos')).includes('JN53ab'), `[${scheme}] locatore valido: portato in JN53ab e mandato alla scheda`);
    b = await page.evaluate(() => window.__board.posBytes);
    check(b[0] === 0 && String.fromCharCode(...b.slice(1)) === 'JN53ab' && b.length === 7, `[${scheme}] posizione di 7 byte: tipo 0 e locatore ASCII`);

    // testo
    await page.fill('#dest', 'ik5xyz');
    await page.click('#invia');
    check(await wait(() => window.__board.done.length === 1), `[${scheme}] testo consegnato in radio dalla scheda finta`);
    b = await B();
    const d0 = b.done[0];
    check(d0.crcOk && Buffer.from(d0.data).toString() === 'Ciao dal telefono, qui IU5HJU' && d0.dest === 'IK5XYZ' && d0.kind === 0, `[${scheme}] testo identico, destinatario IK5XYZ, CRC giusto`);
    check((await page.textContent('#inviomsg')).includes('Consegnato'), `[${scheme}] la pagina dice "Consegnato in radio"`);

    // file piu' grande di un blocco: tre blocchi richiesti a richiesta
    const big = Buffer.alloc(5000); for (let i = 0; i < big.length; i++) big[i] = (i * 31 + 7) & 255;
    await page.click('#t_file');
    await page.setInputFiles('#file', { name: 'dati.bin', mimeType: 'application/octet-stream', buffer: big });
    await page.waitForFunction(() => window.__tel.payload && window.__tel.payload.kind === 1);
    await page.click('#invia');
    check(await wait(() => window.__board.done.length === 2), `[${scheme}] file di 5000 byte consegnato`);
    b = await B();
    check(b.done[1].crcOk && Buffer.compare(Buffer.from(b.done[1].data), big) === 0 && b.done[1].name === 'dati.bin', `[${scheme}] file identico, con il nome`);
    check(b.maxWrite <= 240, `[${scheme}] pacchetti di dati al massimo di 240 byte (${b.maxWrite})`);
    // file troppo grande
    await page.setInputFiles('#file', { name: 'grande.bin', mimeType: 'application/octet-stream', buffer: Buffer.alloc(65537) });
    await page.waitForTimeout(150);
    check((await page.textContent('#file_n')).includes('Troppo grande') && await page.isDisabled('#invia'), `[${scheme}] file di 64 kB + 1: rifiutato dalla pagina`);

    // MTU piccolo: la pagina riduce i pacchetti da sola
    await page.evaluate(() => { window.__board.mtuLimit = 20; window.__tel.chunk = 240; });
    await page.setInputFiles('#file', { name: 'piccolo.bin', mimeType: 'application/octet-stream', buffer: big.subarray(0, 1500) });
    await page.waitForFunction(() => window.__tel.payload && window.__tel.payload.name === 'piccolo.bin');
    await page.click('#invia');
    check(await wait(() => window.__board.done.length === 3, 15000), `[${scheme}] con scritture di al massimo 20 byte la pagina scende a pacchetti piccoli e consegna`);
    b = await B();
    check(b.done[2].crcOk && Buffer.compare(Buffer.from(b.done[2].data), big.subarray(0, 1500)) === 0 && await page.evaluate(() => window.__tel.chunk) === 20, `[${scheme}] file identico con pacchetti da 15 byte`);
    await page.evaluate(() => { window.__board.mtuLimit = 1e9; window.__tel.chunk = 240; });

    // interruzione del collegamento durante l'invio: la pagina si ricollega e manda RESUME
    await page.evaluate(() => { window.__board.dropAtBlock = 2; window.__board.dropped = false; });
    const big2 = Buffer.alloc(6000); for (let i = 0; i < big2.length; i++) big2[i] = (i * 17 + 3) & 255;
    await page.setInputFiles('#file', { name: 'lungo.bin', mimeType: 'application/octet-stream', buffer: big2 });
    await page.waitForFunction(() => window.__tel.payload && window.__tel.payload.name === 'lungo.bin');
    await page.click('#invia');
    check(await wait(() => window.__board.done.length === 4, 15000), `[${scheme}] collegamento caduto a meta': la pagina si ricollega e l'oggetto arriva`);
    b = await B();
    check(b.resumed >= 1 && b.done[3].crcOk && Buffer.compare(Buffer.from(b.done[3].data), big2) === 0, `[${scheme}] dopo la riconnessione manda RESUME (${b.resumed}) e il file e' identico`);

    // annullamento
    await page.evaluate(() => { window.__board.dropAtBlock = -1; });
    await page.setInputFiles('#file', { name: 'annulla.bin', mimeType: 'application/octet-stream', buffer: Buffer.alloc(20000, 5) });
    await page.waitForFunction(() => window.__tel.payload && window.__tel.payload.name === 'annulla.bin');
    await page.click('#invia');
    await wait(() => window.__tel.tx && window.__tel.tx.state === 'sending');
    await page.click('#annulla');
    check(await wait(() => window.__tel.tx.state === 'done') && (await page.textContent('#inviomsg')).includes('Annullato'), `[${scheme}] annullamento: la pagina lo mostra`);

    // errore della scheda: posizione rifiutata
    await page.evaluate(() => { window.__board.noPosition = true; });
    await page.click('#t_testo'); await page.fill('#testo', 'x');
    await page.click('#invia');
    check(await wait(() => window.__tel.tx.state === 'error') && (await page.textContent('#inviomsg')).includes('posizione'), `[${scheme}] errore NO_POSITION dalla scheda: messaggio comprensibile`);
    await page.evaluate(() => { window.__board.noPosition = false; });

    // richiesta in voce prima dei dati (05/12/2026): la scheda in modo Voce risponde ERR_ASKING; il destinatario rifiuta, oppure accetta e la scheda riparte in modo Dati
    await page.evaluate(() => { window.__board.askMode = true; });
    await page.click('#t_testo'); await page.fill('#testo', 'ciao'); await page.fill('#dest', 'ik5pwr');
    await page.click('#invia');
    check(await wait(() => window.__tel.tx.state === 'asking') && (await page.textContent('#inviomsg')).includes('Ho chiesto a IK5PWR'), `[${scheme}] ERR_ASKING: la pagina dice che ha chiesto al destinatario e aspetta (non e' un errore)`);
    check(await page.evaluate(() => window.__board.askReq.dest === 'IK5PWR' && window.__board.askCount === 1), `[${scheme}] il C_BEGIN con destinatario e tipo arriva alla scheda`);
    check(await page.evaluate(() => window.__board.askReq.via === ''), `[${scheme}] senza VIA il BEGIN non porta il campo (formato di prima)`);
    await page.evaluate(() => { const o = window.__tel.tx.obj; window.__board.ev(0x82, [o >> 8, o & 255], 12); });
    check(await wait(() => window.__tel.tx.state === 'error') && (await page.textContent('#inviomsg')).includes('ha rifiutato'), `[${scheme}] il destinatario rifiuta (ERR_ASK_NO): messaggio comprensibile`);
    await page.fill('#via', 'iu5hju/n');                                  // invio via nodo (06/12/2026): il campo VIA porta il nodo; la richiesta in voce e' per il nodo
    await page.click('#invia');
    check(await wait(() => window.__tel.tx.state === 'asking' && window.__board.askCount === 2), `[${scheme}] seconda richiesta`);
    check(await page.evaluate(() => window.__board.askReq.via === 'IU5HJU/N' && window.__board.askReq.dest === 'IK5PWR' && window.__board.askReq.radioOnly === false), `[${scheme}] il BEGIN porta il destinatario e il campo VIA (nodo) in maiuscolo, NET acceso: nessun byte di solo radio`);
    check(await page.evaluate(() => !document.getElementById('netrow').hidden && document.getElementById('net').checked), `[${scheme}] con un VIA compare la casella NET, accesa di partenza`);
    check((await page.textContent('#inviomsg')).includes('IU5HJU/N'), `[${scheme}] il messaggio dice che la richiesta e' per il nodo`);
    await page.evaluate(() => { const o = window.__tel.tx.obj; window.__board.ev(0x82, [o >> 8, o & 255], 13); });
    check(await wait(() => window.__tel.tx.state === 'error') && (await page.textContent('#inviomsg')).includes('non ha risposto'), `[${scheme}] nessuna risposta (ERR_ASK_TIMEOUT): messaggio comprensibile`);
    await page.evaluate(() => { window.__doneBefore = window.__board.done.length; });
    await page.uncheck('#net');                                            // NET spento: il nodo prova solo via radio
    await page.click('#invia');
    check(await wait(() => window.__tel.tx.state === 'asking' && window.__board.askCount === 3), `[${scheme}] terza richiesta`);
    check(await page.evaluate(() => window.__board.askReq.via === 'IU5HJU/N' && window.__board.askReq.radioOnly === true && window.__tel.tx.radioOnly === true), `[${scheme}] NET spento: il BEGIN porta il byte «solo radio» dopo il VIA`);
    await page.check('#net');
    await page.evaluate(() => { window.__board.askMode = false; window.__board.drop(); });                 // il destinatario accetta: la scheda si riavvia in modo Dati (il Bluetooth cade) e si ricollega
    check(await wait(() => window.__tel.connected === true && window.__tel.tx.state === 'asking', 15000), `[${scheme}] il Bluetooth cade per il riavvio della scheda, la pagina si ricollega e resta in attesa della richiesta`);
    await page.evaluate(() => { window.__board.ev(0x8E, 3, 0, 0); });                                        // E_RADIO modo Dati dopo la riconnessione
    check(await wait(() => window.__board.done.length === window.__doneBefore + 1, 15000), `[${scheme}] dopo l'accettazione e il modo Dati la pagina rimanda l'oggetto e viene consegnato`);
    // invio via nodo in modo Dati, senza riavvio (12/12/2026): ERR_ASKING, poi ERR_ASK_GO (il nodo ha detto SI): la pagina rimanda lo stesso C_BEGIN e l'oggetto parte
    await page.evaluate(() => { window.__board.askMode = true; window.__doneBefore2 = window.__board.done.length; window.__board.askCount = 0; });
    await page.click('#invia');
    check(await wait(() => window.__tel.tx.state === 'asking' && window.__board.askCount === 1), `[${scheme}] via nodo in Dati: la scheda risponde ERR_ASKING e la pagina aspetta`);
    await page.evaluate(() => { window.__board.askMode = false; const o = window.__tel.tx.obj; window.__board.ev(0x82, [o >> 8, o & 255], 14); });      // il nodo ha detto SI: ERR_ASK_GO
    check(await wait(() => window.__board.done.length === window.__doneBefore2 + 1, 15000), `[${scheme}] con ERR_ASK_GO la pagina rimanda il BEGIN (senza riconnettersi) e l'oggetto viene consegnato`);
    await page.evaluate(() => { window.__board.done.pop(); });
    await page.evaluate(() => { window.__board.askMode = false; window.__board.done.pop(); });    // l'oggetto della prova non conta per le prove che seguono

    // ricezione dalla radio
    await page.evaluate(() => window.__board.radioReceive(0x0ABC, 0, new TextEncoder().encode('Risposta da IK5XYZ via radio'), 'IK5XYZ'));
    check(await wait(() => document.getElementById('ricevuti').textContent.includes('Risposta da IK5XYZ via radio')), `[${scheme}] testo ricevuto dalla radio: mostrato con il CRC giusto`);
    check(await wait(() => window.__board.rxAck === 0x0ABC) && (await page.textContent('#ricevuti')).includes('CRC giusto'), `[${scheme}] la pagina conferma alla scheda (RX_ACK)`);
    // arrivo visibile ovunque (14/12/2026): riquadro fisso in alto, numerino sulla barra in basso, suono e notifica del sistema
    check(await wait(() => !document.getElementById('toast').hidden && /Ricevuto da IK5XYZ: un testo/.test(document.getElementById('toasttxt').textContent)), `[${scheme}] all'arrivo compare il riquadro «Ricevuto da IK5XYZ»`);
    check(await page.evaluate(() => { const t = document.getElementById('toast'), r = t.getBoundingClientRect(), st = getComputedStyle(t); return st.position === 'fixed' && r.top >= 0 && r.top < 20; }), `[${scheme}] il riquadro e' fisso in alto: si vede anche se la pagina e' scrollata in basso`);
    await page.evaluate(() => { window.scrollTo(0, document.body.scrollHeight); });
    check(await page.evaluate(() => { const r = document.getElementById('toast').getBoundingClientRect(); return r.top >= 0 && r.bottom > 0 && r.top < 20; }), `[${scheme}] scrollati in fondo il riquadro resta in cima alla finestra`);
    check(await page.evaluate(() => window.__notifiche && window.__notifiche.length >= 1 && /ricevuto da IK5XYZ/.test(window.__notifiche[0][0])), `[${scheme}] nell'app arriva anche la notifica del sistema`);
    check(await page.evaluate(() => window.__suoni && window.__suoni.includes('arrivo')), `[${scheme}] suona il segnale di arrivo`);
    check(await page.isVisible('#nav') && (await page.$$eval('#nav a', a => a.map(x => x.textContent.replace(/\d+$/, '')))).join('|') === 'Scheda|Invia|Ricevuti|Mappa', `[${scheme}] la barra in basso porta alle quattro parti`);
    await page.click('#toastvai');
    check(await wait(() => document.getElementById('toast').hidden), `[${scheme}] «Vedi» chiude il riquadro e porta ai ricevuti`);

    // immagine: compressione nel telefono
    await page.click('#t_img');
    const png = await page.evaluate(async () => { const c = document.createElement('canvas'); c.width = 640; c.height = 480; const x = c.getContext('2d'); for (let i = 0; i < 40; i++) { x.fillStyle = `hsl(${i * 9}, 80%, 50%)`; x.fillRect(i * 16, (i * 37) % 400, 40, 80); } const bl = await new Promise(r => c.toBlob(r, 'image/png')); return Array.from(new Uint8Array(await bl.arrayBuffer())); });
    await page.selectOption('#target', '5000');
    await page.setInputFiles('#img', { name: 'foto.png', mimeType: 'image/png', buffer: Buffer.from(png) });
    check(await wait(() => window.__tel.payload && window.__tel.payload.kind === 2), `[${scheme}] immagine ridimensionata e compressa nel telefono`);
    const ip = await page.evaluate(() => ({ n: window.__tel.payload.data.length, w: window.__tel.payload.w, h: window.__tel.payload.h, name: window.__tel.payload.name, jpg: window.__tel.payload.data[0] === 0xFF && window.__tel.payload.data[1] === 0xD8 }));
    check(ip.jpg && ip.n <= 5000 && ip.w > 0 && ip.w <= 320 && ip.name === 'foto.jpg', `[${scheme}] JPEG di ${ip.n} byte (massimo 5000), ${ip.w}x${ip.h}, nome foto.jpg`);
    await page.click('#invia');
    check(await wait(() => window.__board.done.length === 5, 15000), `[${scheme}] immagine consegnata in radio`);
    b = await B();
    check(b.done[4].kind === 2 && b.done[4].crcOk && b.done[4].data[0] === 0xFF, `[${scheme}] tipo immagine, CRC giusto, inizia con il marcatore JPEG`);
    const dd = b.done[4].data, le = b.done[4].lends;
    let sof2 = false; for (let i = 2; i + 4 < dd.length && dd[i] === 0xFF; ) { if (dd[i + 1] === 0xC2) { sof2 = true; break; } if (dd[i + 1] === 0xDA) break; i += 2 + ((dd[i + 2] << 8) | dd[i + 3]); }
    check(sof2, `[${scheme}] l'immagine mandata alla scheda e' un JPEG PROGRESSIVO (SOF2): la canvas lo scrive normale e la pagina lo trasforma senza perdite`);
    check(le.length === 3 && le[2] === dd.length && le[0] < le[1] && le[0] % 16 === 0 && le[1] % 16 === 0, `[${scheme}] il BEGIN porta tre livelli (fine a ${le.join(', ')} byte), i primi due su confini di pezzo`);
    check(dd[dd.length - 2] === 0xFF && dd[dd.length - 1] === 0xD9 && (await page.textContent('#img_n')).includes('3 livelli'), `[${scheme}] il file finisce con EOI e la pagina dice quanti livelli ha`);

    const noScroll = await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth);
    // CQ di gruppo: reinvio alla migliore e alla peggiore (E_RETRY 0x95): l'operatore conferma, il reinvio e' punto-punto alla stazione scelta
    await page.click('#t_testo'); await page.fill('#testo', 'CQ di prova'); await page.fill('#dest', 'cq');
    await page.evaluate(() => { window.__board.retry = ['IZ5FSN', 'IK5XYZ']; window.__retryBefore = window.__board.done.length; });
    await page.click('#invia');
    check(await wait(() => window.__board.done.length === window.__retryBefore + 1) && await wait(() => !document.getElementById('ritenta').hidden), `[${scheme}] CQ di gruppo: finito l'invio compare la proposta di reinvio`);
    check(await page.evaluate(() => { const bs = [...document.querySelectorAll('#ritenta button')].map(x => x.dataset.call); return bs.length === 2 && bs[0] === 'IZ5FSN' && bs[1] === 'IK5XYZ'; }) && (await page.textContent('#ritenta')).includes('meglio sentita') && (await page.textContent('#ritenta')).includes('peggio sentita'), `[${scheme}] due pulsanti: prima la meglio sentita, poi la peggio sentita`);
    await page.evaluate(() => { window.__board.retry = null; });
    await page.click('#ritenta button[data-call="IZ5FSN"]');
    check(await wait(() => window.__board.done.length === window.__retryBefore + 2) && await page.evaluate(() => window.__board.done[window.__board.done.length - 1].dest === 'IZ5FSN' && document.getElementById('ritenta').hidden), `[${scheme}] «Riprova a IZ5FSN»: nuovo invio punto-punto a IZ5FSN e il pannello si chiude`);
    check(noScroll, `[${scheme}] nessuno scorrimento orizzontale a 390 px`);
    // invio con la scheda in modo Voce (14/12/2026): la pagina la porta ai Dati (MODO DATI, riavvio), aspetta il ricollegamento e il modo Dati, poi rimanda l'oggetto
    const loadCfgSafe = async () => { for (let k = 0; k < 20; k++) { if (await page.evaluate(() => loadCfg().then(() => true, () => false))) return true; await new Promise(r => setTimeout(r, 500)); } return false; };       // sotto carico la pagina puo' essere ancora in ricollegamento
    await page.evaluate(() => { const b = window.__board; b.askMode = false; b.voiceMode = true; b.cfg.mode = 1; b.dropOnRestart = true; b.beginCount = 0; window.__doneBefore3 = b.done.length; });
    await page.click('#t_testo'); await page.fill('#testo', 'ciao'); await page.fill('#dest', 'ik5pwr'); await page.fill('#via', '');
    await wait(() => !window.__tel.tx || ['done', 'error'].includes(window.__tel.tx.state), 45000);          // l'invio di prima deve essere chiuso (sotto carico l'evento di fine arriva dopo)
    await page.click('#invia');
    check(await wait(() => window.__tel.tx.state === 'modo' && window.__board.cfg.mode === 0), `[${scheme}] ERR_MODE dalla scheda in Voce: la pagina non rifiuta, manda MODO DATI e aspetta`);
    check((await page.textContent('#inviomsg')).includes('Dati'), `[${scheme}] il messaggio dice che porta la scheda in modo Dati`);
    check(await wait(() => window.__tel.connected === true && window.__tel.tx.state === 'modo', 45000), `[${scheme}] la scheda si riavvia (il Bluetooth cade) e la pagina si ricollega restando in attesa`);
    check(await page.evaluate(() => window.__board.beginCount === 1), `[${scheme}] finche' la scheda non e' in modo Dati non parte un secondo BEGIN`);
    await page.evaluate(() => { window.__board.ev(0x8E, 3, 0, 0); });                                        // E_RADIO modo Dati dopo il riavvio
    check(await wait(() => window.__board.done.length === window.__doneBefore3 + 1, 45000) && await page.evaluate(() => window.__board.beginCount === 2), `[${scheme}] con il modo Dati la pagina rimanda lo stesso invio e viene consegnato (2 BEGIN in tutto)`);
    await page.evaluate(() => { window.__board.done.pop(); });
    // la pagina sa gia' che la scheda e' in Voce (impostazioni lette): niente BEGIN a vuoto, subito MODO DATI
    await wait(() => window.__tel.connected === true, 45000);
    await page.evaluate(() => { const b = window.__board; b.voiceMode = true; b.cfg.mode = 1; b.beginCount = 0; window.__doneBefore4 = b.done.length; });
    await loadCfgSafe();
    check(await page.evaluate(() => window.__tel.cfg.mode === '1'), `[${scheme}] la pagina ha letto «mode=1» dalla scheda`);
    await wait(() => !window.__tel.tx || ['done', 'error'].includes(window.__tel.tx.state), 45000);          // l'invio di prima deve essere chiuso (sotto carico l'evento di fine arriva dopo)
    await page.click('#invia');
    check(await wait(() => window.__tel.tx.state === 'modo' && window.__board.cfg.mode === 0), `[${scheme}] sapendo che e' in Voce: passa subito ai Dati`);
    check(await page.evaluate(() => window.__board.beginCount === 0), `[${scheme}] senza mandare nessun BEGIN a vuoto`);
    check(await wait(() => window.__tel.connected === true && window.__tel.tx.state === 'modo', 45000), `[${scheme}] si ricollega`);
    await page.evaluate(() => { window.__board.ev(0x8E, 3, 0, 0); });
    const okC = await wait(() => window.__board.done.length === window.__doneBefore4 + 1, 45000);
    if (!okC) console.log('DIAG', await page.evaluate(() => JSON.stringify({ st: window.__tel.tx && window.__tel.tx.state, conn: window.__tel.connected, sess: !!window.__board.sess, begins: window.__board.beginCount, voice: window.__board.voiceMode })), await page.textContent('#inviomsg'));
    check(okC && await page.evaluate(() => window.__board.beginCount === 1), `[${scheme}] consegnato con un solo BEGIN`);
    await page.evaluate(() => { window.__board.done.pop(); });
    // Annulla mentre aspetta il riavvio; e il riavvio che non arriva
    await wait(() => window.__tel.connected === true, 45000);
    await page.evaluate(() => { const b = window.__board; b.voiceMode = true; b.cfg.mode = 1; b.dropOnRestart = false; b.beginCount = 0; });
    await loadCfgSafe();
    await wait(() => !window.__tel.tx || ['done', 'error'].includes(window.__tel.tx.state), 45000);          // l'invio di prima deve essere chiuso (sotto carico l'evento di fine arriva dopo)
    await page.click('#invia');
    check(await wait(() => window.__tel.tx.state === 'modo'), `[${scheme}] (senza riavvio vero) la pagina aspetta in stato «modo»`);
    await page.click('#annulla');
    check(await wait(() => window.__tel.tx.state === 'error') && (await page.textContent('#inviomsg')).includes('Annullato'), `[${scheme}] «Annulla» mentre aspetta il modo Dati: annullato, nessun comando di annullo alla scheda`);
    await wait(() => window.__tel.connected === true, 45000);
    await page.evaluate(() => { const b = window.__board; b.voiceMode = false; b.cfg.mode = 0; b.dropOnRestart = false; });
    await loadCfgSafe();

    check(errors.length === 0, `[${scheme}] nessun errore nella console: ${errors.join(' | ')}`);
    await ctx.close();
  }
  // nell'app (15/12/2026) il GPS lo legge il servizio nativo e arriva con l'evento «posizione»: a schermo spento il WebView ferma navigator.geolocation. Qui un finto servizio nativo; il GPS del WebView e' VIETATO
  // (lancia un errore se la pagina lo usa), e si controlla che i fix del servizio arrivino alla scheda, che il servizio si fermi con il GPS e che senza plugin la pagina torni al GPS del WebView.
  {
    const ctxN = await browser.newContext({ viewport: { width: 390, height: 900 }, permissions: ['geolocation'], geolocation: { latitude: 10.0, longitude: 10.0 } });
    const pN = await ctxN.newPage();
    await pN.addInitScript(MOCK);
    await pN.addInitScript(() => {
      window.__nat = { avvii: 0, fermi: 0, cb: null, arm: [], inviata: 0 };
      window.__posNativo = (id, on) => window.__nat.arm.push([id, on]);                       // invio nativo della posizione (18/12/2026)
      window.__posInviata = () => { window.__nat.inviata++; };
      window.__posNativa = async cb => { window.__nat.avvii++; window.__nat.cb = cb; return async () => { window.__nat.fermi++; window.__nat.cb = null; }; };
      navigator.geolocation.watchPosition = () => { window.__webviewGps = true; return 1; };            // se la pagina usa il GPS del WebView lo si vede
    });
    await pN.goto(`http://127.0.0.1:${port}/telefono.html`);
    await pN.click('#connetti');
    check(await pN.waitForFunction(() => window.__nat.avvii === 1 && window.__nat.cb, null, { timeout: 6000 }).then(() => true, () => false), 'GPS nativo: alla connessione la pagina avvia il servizio nativo (una volta)');
    check(await pN.evaluate(() => !window.__webviewGps), 'GPS nativo: la pagina NON usa il GPS del WebView');
    await pN.evaluate(() => window.__nat.cb({ lat: 43.9, lon: 11.2, acc: 5, t: Date.now() }));
    check(await pN.waitForFunction(() => window.__board && window.__board.pos && /43\.90000/.test(document.getElementById('pos').textContent), null, { timeout: 4000 }).then(() => true, () => false), 'GPS nativo: il fix del servizio arriva alla scheda come posizione');
    await pN.evaluate(() => window.__nat.cb({ lat: 43.9, lon: 11.2000001, acc: 5, t: Date.now() }));
    await pN.evaluate(() => window.__nat.cb({ lat: 43.95, lon: 11.25, acc: 5, t: Date.now() }));
    check(await pN.waitForFunction(() => /43\.95000/.test(document.getElementById('pos').textContent), null, { timeout: 4000 }).then(() => true, () => false), 'GPS nativo: uno spostamento oltre 25 m aggiorna la posizione (fermi no, come prima)');
    check(await pN.evaluate(() => window.__nat.arm.length >= 1 && window.__nat.arm[0][0] === 'AA:BB:CC:DD:EE:FF' && window.__nat.arm[0][1] === true), 'invio nativo: con la scheda collegata e il GPS che guida, la pagina arma il servizio con l\'indirizzo della scheda');
    check(await pN.evaluate(() => window.__nat.inviata >= 1), 'invio nativo: a ogni posizione mandata la pagina dice al servizio che e\' viva');
    {   // un fix consegnato dopo un congelamento (emesso piu' di 15 s fa) si scarta: la posizione non torna indietro
      await pN.evaluate(() => window.__nat.cb({ lat: 44.5, lon: 12.5, acc: 5, t: Date.now() - 200000, em: Date.now() - 200000 }));
      check(await pN.evaluate(() => /43\.95000/.test(document.getElementById('pos').textContent)), 'fix vecchio (emesso 200 s fa, consegnato in ritardo): scartato');
      await pN.evaluate(() => window.__nat.cb({ lat: 44.0, lon: 12.0, acc: 5, t: Date.now(), em: Date.now() - 2000 }));
      check(await pN.waitForFunction(() => /44\.00000/.test(document.getElementById('pos').textContent), null, { timeout: 4000 }).then(() => true, () => false), 'fix emesso 2 s fa: accettato');
    }
    await pN.evaluate(() => window.__nat.cb({ lat: 'x', lon: null }));
    check(await pN.evaluate(() => /44\.00000|43\.95000/.test(document.getElementById('pos').textContent)), 'GPS nativo: un evento senza coordinate si ignora');
    await pN.evaluate(() => fermaGps());
    check(await pN.evaluate(() => window.__nat.fermi === 1 && !window.__nat.cb), 'GPS nativo: fermando il GPS si ferma anche il servizio');
    check(await pN.evaluate(() => { const a = window.__nat.arm; return a.length >= 2 && a[a.length - 1][0] === '' && a[a.length - 1][1] === false; }), 'invio nativo: fermando il GPS il servizio viene disarmato');
    await ctxN.close();
    const ctxM = await browser.newContext({ viewport: { width: 390, height: 900 }, permissions: ['geolocation'], geolocation: { latitude: 43.5, longitude: 11.5 } });
    const pM = await ctxM.newPage();
    await pM.addInitScript(MOCK);
    await pM.addInitScript(() => { window.__posNativa = async () => null; });                         // plugin assente: la funzione risponde null
    await pM.goto(`http://127.0.0.1:${port}/telefono.html`);
    await pM.click('#connetti');
    check(await pM.waitForFunction(() => window.__board && window.__board.pos && /43\.50000/.test(document.getElementById('pos').textContent), null, { timeout: 6000 }).then(() => true, () => false), 'GPS nativo assente: la pagina torna al GPS del WebView e la posizione arriva lo stesso');
    await ctxM.close();
  }
  // con il GPS del telefono consentito: la posizione arriva da sola alla scheda, senza toccare nulla (passi 1 e 2 uniti)
  {
    const ctx3 = await browser.newContext({ viewport: { width: 390, height: 900 }, permissions: ['geolocation'], geolocation: { latitude: 43.87489, longitude: 11.05226 } });
    const p3 = await ctx3.newPage();
    await p3.addInitScript(MOCK);
    await p3.addInitScript(() => { window.__svc = []; window.__posServizio = on => window.__svc.push(on); });      // il servizio in primo piano dell'app (qui solo contato)
    await p3.addInitScript(() => { window.__notifiche = []; window.__notifica = (t, x) => window.__notifiche.push([t, x]); });      // la notifica del sistema dell'app (qui solo registrata)
    await p3.goto(`http://127.0.0.1:${port}/telefono.html`);
    await p3.evaluate(() => { window.__suoni = []; const o = window.suona; window.suona = t => { window.__suoni.push(t); o(t); }; });      // i suoni (qui solo registrati)
    await p3.click('#connetti');
    const ok3 = await p3.waitForFunction(() => window.__board && window.__board.pos && /GPS assoluta/.test(document.getElementById('pos').textContent), null, { timeout: 6000 }).then(() => true, () => false);
    check(ok3, 'con il GPS consentito: alla connessione la posizione (GPS assoluta) passa da sola alla scheda');
    check((await p3.textContent('#pos')).includes('43.87489'), 'la posizione mostrata e quella del GPS del telefono');
    // posizione continua (watchPosition): fermi o spostamento piccolo = nessun nuovo POSITION; spostamento oltre 25 m = nuovo POSITION; GPS che manca = resta l'ultimo punto
    const nPos = () => p3.evaluate(() => window.__board.cmds ? window.__board.cmds.length : 0);
    const posW = () => p3.evaluate(() => window.__board.posWrites || 0);
    await ctx3.setGeolocation({ latitude: 43.87493, longitude: 11.05226 });          // circa 4 m
    await p3.waitForTimeout(500);
    check((await p3.textContent('#pos')).includes('43.87489') && !(await p3.textContent('#pos')).includes('43.87493'), 'spostamento di pochi metri: la posizione non si rimanda');
    await ctx3.setGeolocation({ latitude: 43.87600, longitude: 11.05226 });          // circa 123 m
    const okMove = await p3.waitForFunction(() => /43\.87600/.test(document.getElementById('pos').textContent) && /aggiornata alle \d\d:\d\d:\d\d/.test(document.getElementById('pos').textContent), null, { timeout: 4000 }).then(() => true, () => false);
    check(okMove, 'spostamento oltre 25 m: la pagina aggiorna la posizione e mostra l\'ora dell\'aggiornamento');
    check(await p3.evaluate(() => { const t = document.getElementById('pdtxt').textContent; return /primo fix dal GPS/.test(t) && /posizione inviata alla scheda: ok/.test(t) && /Bluetooth: collegato/.test(t) && /ultimo fix dal GPS: \d\d:\d\d:\d\d/.test(document.getElementById('pdsum').textContent) && /collegata/.test(document.getElementById('pdsum').textContent); }), 'diario della posizione: fix, invio alla scheda e collegamento Bluetooth hanno la loro riga con l\'ora');
    await p3.evaluate(() => { Object.defineProperty(document, 'visibilityState', { value: 'hidden', configurable: true }); document.dispatchEvent(new Event('visibilitychange')); });
    check(await p3.evaluate(() => /NASCOSTA/.test(document.getElementById('pdtxt').textContent)), 'diario della posizione: lo schermo spento (pagina nascosta) e\' registrato');
    check(await p3.evaluate(() => { const b = window.__board.posBytes; return b && b.length === 7 && b[0] === 1; }), 'la scheda riceve la nuova posizione GPS di 7 byte');
    check(await p3.evaluate(() => window.__svc.length === 1 && window.__svc[0] === true), 'nell\'app il GPS continuo accende il servizio in primo piano (una volta)');
    // il GPS tace: dopo 30 s senza fix la pagina scrive l'ultimo punto con la sua eta'
    await p3.evaluate(() => { gpsFixMs = Date.now() - 150000; controllaEta(); });
    check(/ultimo punto di 3 min fa, 43\.87600/.test(await p3.textContent('#pos')), 'GPS che tace: la pagina scrive «ultimo punto di 3 min fa» con le coordinate');
    // tracce sulla mappa: la mia (punti mandati alla scheda) e quella di una stazione di cui arriva la posizione GPS in un testo
    check(await p3.evaluate(() => MAPPA.m && MAPPA.m.tracks().count() >= 2) && await p3.locator('#mapapp path[stroke-width="5"]').count() >= 1 && await p3.locator('#mapapp path[fill="#e53935"]').count() >= 1 && await p3.locator('#mapapp .car').count() >= 1, 'tracce (stile aprs.fi): la mia traccia ha almeno 2 punti, sulla mappa ci sono la linea spessa, un pallino rosso per punto e l\'icona all\'ultimo');
    await p3.evaluate(() => { const t = new TextEncoder(), la = Math.round((44.1 + 90) / 180 * 16777216), lo = Math.round((11.2 + 180) / 360 * 16777216); const call = Array.from(t.encode('IK5XYZ')), txt = Array.from(t.encode('Sono in marcia')), pos = [1, la >> 16 & 255, la >> 8 & 255, la & 255, lo >> 16 & 255, lo >> 8 & 255, lo & 255]; window.__board.ev(0x8D, 0xB4, 7, call.length, call, pos, 9, txt.length, txt); });
    check(await p3.waitForFunction(() => { const v = MAPPA.m && MAPPA.m.tracks().visible(Date.now()); return v && v.IK5XYZ && v.IK5XYZ.length === 1 && Math.abs(v.IK5XYZ[0].lat - 44.1) < 0.001; }, null, { timeout: 4000 }).then(() => true, () => false), 'tracce: un testo con posizione GPS apre la traccia del mittente (IK5XYZ)');
    check((await p3.textContent('#mapapp')).includes('IK5XYZ') && (await p3.textContent('#mapapp')).includes('io'), 'tracce: sulla mappa si leggono «io» e il nominativo del mittente');
    // segui una stazione (15/12/2026): un tocco sull'icona e la mappa resta sulla sua ultima posizione, a ogni punto nuovo, finche' non si preme «Smetti di seguire»
    check(await p3.evaluate(() => { const c = document.querySelector('#mapapp .car').getBoundingClientRect(), l = document.querySelector('#mapapp .mk.trk').getBoundingClientRect(); return Math.abs((l.top + l.height / 2) - (c.top + c.height / 2)) <= 3 && l.left - (c.left + c.width / 2) <= 20; }), 'tracce: nell\'app il nominativo sta accanto all\'icona (stessa altezza, a meno di 20 px)');
    check(await p3.isHidden('#mapafollow'), 'segui: all\'inizio il banner non c\'e\'');
    await p3.locator('#mapapp .mk.trk', { hasText: 'IK5XYZ' }).click();
    check(await p3.isVisible('#mapafollow') && (await p3.textContent('#mapafollowcall')).includes('IK5XYZ'), 'segui: un tocco sull\'icona di IK5XYZ apre il banner «Segui IK5XYZ»');
    check(await p3.evaluate(() => { const c = MAPPA.m.map().getCenter(); return Math.abs(c.lat - 44.1) < 0.002 && Math.abs(c.lng - 11.2) < 0.002; }), 'segui: la mappa si centra sulla sua ultima posizione');
    await p3.evaluate(() => { MAPPA.m.map().setView([40.0, 9.0], 9, { animate: false }); MAPPA.m.addTrack('IK5XYZ', { lat: 44.12, lon: 11.22 }, Date.now() + 90000); });
    check(await p3.evaluate(() => { const c = MAPPA.m.map().getCenter(); return Math.abs(c.lat - 44.12) < 0.002 && Math.abs(c.lng - 11.22) < 0.002; }), 'segui: con un punto nuovo la mappa torna sulla nuova ultima posizione anche se era stata spostata');
    await p3.click('#mapasmetti');
    check(await p3.isHidden('#mapafollow') && await p3.evaluate(() => MAPPA.m.following() === ''), 'segui: «Smetti di seguire» toglie il banner');
    await p3.evaluate(() => { MAPPA.m.map().setView([40.0, 9.0], 9, { animate: false }); MAPPA.m.addTrack('IK5XYZ', { lat: 44.14, lon: 11.24 }, Date.now() + 180000); });
    check(await p3.evaluate(() => Math.abs(MAPPA.m.map().getCenter().lat - 40.0) < 0.5), 'segui: dopo «Smetti di seguire» la mappa non si muove piu\' da sola');
    await p3.selectOption('#mapatraccia', '900000');
    check(await p3.evaluate(() => MAPPA.m.tracks().getWindow() === 900000 && localStorage.getItem('vl_tracce_finestra') === '900000'), 'tracce: la finestra scelta (15 minuti) vale subito e si ricorda');
    await p3.selectOption('#mapatraccia', '3600000');
    await ctx3.setGeolocation({ latitude: 43.87601, longitude: 11.05226 });          // il fix torna (4 m dopo): la pagina si riallinea e rimanda il punto
    check(await p3.waitForFunction(() => /aggiornata alle/.test(document.getElementById('pos').textContent) && /43\.87601/.test(document.getElementById('pos').textContent), null, { timeout: 4000 }).then(() => true, () => false), 'il GPS torna: la pagina mostra di nuovo la posizione aggiornata');
    await p3.click('#mapatracciacancella');
    check(await p3.evaluate(() => MAPPA.m.tracks().count() === 0 && !localStorage.getItem('vl_tracce')), 'tracce: «Cancella le tracce» le toglie dalla mappa e dalla memoria');
    // l'avviso del nodo (13/12/2026): il nodo ha un oggetto per questa scheda; la pagina lo mostra con SI e NO e risponde alla scheda
    check(await p3.isHidden('#avviso'), 'avviso del nodo: senza avviso il riquadro non si vede');
    await p3.evaluate(() => { window.__board.avviso = { da: 'IU5HJU/N', cosa: 'IMG 9KB', orig: 'IZ5FSN', sec: 17 }; });
    check(await p3.waitForFunction(() => !document.getElementById('avviso').hidden && /IU5HJU\/N vuole mandarti IMG 9KB \(da IZ5FSN\)\. Accetti\? \(ancora 17 s\)/.test(document.getElementById('avvtesto').textContent), null, { timeout: 8000 }).then(() => true, () => false), 'avviso del nodo: la pagina mostra chi, cosa e da chi, con i secondi che restano');
    check(await p3.evaluate(() => getComputedStyle(document.getElementById('avviso')).position === 'fixed' && window.__suoni.includes('avviso') && window.__notifiche.some(n => /avviso dal nodo/.test(n[0]))), 'avviso del nodo: riquadro fisso in alto, suono di avviso e notifica del sistema');
    await p3.click('#avvsi');
    check(await p3.waitForFunction(() => window.__board.avvisoRisposta === 'SI' && document.getElementById('avviso').hidden, null, { timeout: 5000 }).then(() => true, () => false), 'avviso del nodo: «SÌ» risponde alla scheda e chiude il riquadro');
    await p3.evaluate(() => { window.__board.avvisoRisposta = null; window.__board.avviso = { da: 'IU5HJU/N', cosa: 'IMG 9KB', orig: '', sec: 9 }; });
    check(await p3.waitForFunction(() => !document.getElementById('avviso').hidden && !/\(da /.test(document.getElementById('avvtesto').textContent), null, { timeout: 8000 }).then(() => true, () => false), 'avviso del nodo: senza mittente originale non scrive «da»');
    await p3.click('#avvno');
    check(await p3.waitForFunction(() => window.__board.avvisoRisposta === 'NO' && document.getElementById('avviso').hidden, null, { timeout: 5000 }).then(() => true, () => false), 'avviso del nodo: «NO» risponde alla scheda');
    // fasi dell'invio dalla scheda (E_PHASE): la negoziazione si vede passo per passo, con l'FSK in evidenza
    await p3.evaluate(() => { window.__board.phases = true; });
    await p3.fill('#testo', 'Prova delle fasi');
    await p3.click('#invia');
    const okFasi = await p3.waitForFunction(() => document.querySelectorAll('#fasi li').length >= 6, null, { timeout: 6000 }).then(() => true, () => false);
    check(okFasi, 'le fasi dell\'invio compaiono come elenco (HELLO, misura, cambio, prova, risultato, trasferimento)');
    const fasi = await p3.$$eval('#fasi li', els => els.map(e => e.textContent + (e.className ? ' [' + e.className + ']' : '')));
    check(fasi[0].startsWith('Cerco il destinatario') && fasi[2].startsWith('Passo a R0 FSK') && fasi[4].includes('8 su 8 ricevute') && fasi[4].includes('regge') && fasi[5].startsWith('Invio a R0 FSK'), 'i testi delle fasi sono giusti: ' + fasi.join(' | '));
    check(fasi[2].includes('[fsk]') && fasi[5].includes('[fsk]'), 'i passi sui gradini FSK sono evidenziati');
    // mappa nell'app: segue le fasi e il mittente/nodi arrivano con E_PEER
    check(/^(Invio|Consegnato)/.test(await p3.textContent('#mapastato')), 'la mappa segue l\'invio: stato "' + (await p3.textContent('#mapastato')) + '"');
    check(await p3.locator('#mapapp .mk:not(.trk)').count() >= 1, 'la mappa mostra la propria stazione (posizione GPS del telefono)');
    await p3.evaluate(() => { const u = n => [(n >> 16) & 255, (n >> 8) & 255, n & 255]; const q = (v, lo, sp) => Math.round((v - lo) / sp * 16777216);
      window.__board.ev(0x94, 0, 4, 0x49, 0x30, 0x4D, 0x41, 1, ...u(q(43.95, -90, 180)), ...u(q(11.30, -180, 360)));
      window.__board.ev(0x94, 2, 2, 0x4E, 0x31, 1, ...u(q(43.80, -90, 180)), ...u(q(11.20, -180, 360))); });
    await p3.waitForFunction(() => document.querySelectorAll('#mapapp .mk:not(.trk)').length >= 3, null, { timeout: 3000 }).catch(() => {});
    check(await p3.locator('#mapapp .mk:not(.trk)').count() === 3, 'E_PEER: compaiono io, il mittente I0MA e il nodo N1');
    const z = await p3.evaluate(() => { const m = window.MappaApp && document.getElementById('mapapp')._leaflet_id; return m ? true : false; });
    check(z, 'la mappa Leaflet e\' creata');
    // mappa senza Internet: pacchetto MBTiles caricato da file, tessere dal pacchetto (nessuna richiesta a OpenStreetMap)
    const tmp = fs.mkdtempSync(path.join(require('os').tmpdir(), 'vl-tess-'));
    const gen = require('child_process').spawnSync('python3', ['-c', `import sys; sys.path.insert(0, 'tests/sim'); import test_tessere as t; t.genera(${JSON.stringify(path.join(tmp, 't'))})`], { cwd: path.resolve(__dirname, '../..') });
    const mk = require('child_process').spawnSync('python3', ['tools/tessere_zona.py', 'crea', path.join(tmp, 't'), path.join(tmp, 'z.mbtiles'), '--nome', 'Prova'], { cwd: path.resolve(__dirname, '../..') });
    check(gen.status === 0 && mk.status === 0, 'pacchetto di prova creato');
    const osm = []; await p3.route('https://tile.openstreetmap.org/**', r => { osm.push(r.request().url()); r.abort(); });
    await p3.setInputFiles('#tilefile', path.join(tmp, 'z.mbtiles'));
    await p3.waitForFunction(() => /86 tessere/.test(document.getElementById('tilestato').textContent), null, { timeout: 8000 }).catch(() => {});
    check(/86 tessere/.test(await p3.textContent('#tilestato')), 'pacchetto letto: ' + (await p3.textContent('#tilestato')));
    await p3.waitForFunction(() => document.querySelectorAll('#mapapp .leaflet-tile-loaded').length > 0, null, { timeout: 15000 }).catch(() => {});
    check(await p3.evaluate(() => document.querySelectorAll('#mapapp .leaflet-tile-loaded').length) > 0, 'la mappa disegna tessere del pacchetto');
    const osm0 = osm.length; await p3.waitForTimeout(500);
    check(osm.length === osm0 && osm.length === 0, 'con il pacchetto nessuna richiesta a OpenStreetMap (' + osm.length + ')');
    await p3.setInputFiles('#tilefile', { name: 'x.mbtiles', mimeType: 'application/octet-stream', buffer: Buffer.from('non e un database') });
    await p3.waitForFunction(() => /non valido/.test(document.getElementById('tilestato').textContent), null, { timeout: 5000 }).catch(() => {});
    check(/non valido/.test(await p3.textContent('#tilestato')), 'un file qualsiasi viene rifiutato con un messaggio');
    await p3.evaluate(() => document.querySelectorAll('#mapasec details').forEach(d => { d.open = true; }));
    await p3.click('#tiletogli');
    await p3.waitForFunction(() => /Nessun pacchetto/.test(document.getElementById('tilestato').textContent), null, { timeout: 3000 }).catch(() => {});
    check(/Nessun pacchetto/.test(await p3.textContent('#tilestato')), 'il pacchetto si toglie');
    // rubrica della zona: file caricato, nodi tratteggiati, ricordata dopo il ricaricamento
    const rub = JSON.stringify({ formato: 'vl-rubrica-1', zona: 'Prova', nodi: [{ call: 'N9', lat: 43.9, lon: 11.2 }, { call: 'N8', lat: 43.7, lon: 11.0 }] });
    await p3.setInputFiles('#rubfile', { name: 'rubrica-zona.json', mimeType: 'application/json', buffer: Buffer.from(rub) });
    await p3.waitForFunction(() => /2 nodi/.test(document.getElementById('rubstato').textContent), null, { timeout: 3000 }).catch(() => {});
    check(/2 nodi/.test(await p3.textContent('#rubstato')), 'rubrica caricata: ' + (await p3.textContent('#rubstato')));
    check(await p3.locator('#mapapp .mk.rub').count() === 2, 'i nodi della rubrica compaiono tratteggiati');
    await p3.reload();
    check(/2 nodi/.test(await p3.textContent('#rubstato')), 'la rubrica si ricorda dopo il ricaricamento');
    await p3.setInputFiles('#rubfile', { name: 'x.json', mimeType: 'application/json', buffer: Buffer.from('{"a":1}') });
    await p3.waitForFunction(() => /non valido/.test(document.getElementById('rubstato').textContent), null, { timeout: 3000 }).catch(() => {});
    check(/non valido/.test(await p3.textContent('#rubstato')), 'un file sbagliato viene rifiutato con un messaggio');
    await ctx3.close();
  }
  // senza Web Bluetooth (iPhone): avviso e pulsante spento
  const ctx2 = await browser.newContext({ viewport: { width: 390, height: 900 } });
  const p2 = await ctx2.newPage();
  await p2.addInitScript(() => { Object.defineProperty(navigator, 'bluetooth', { value: undefined, configurable: true }); });
  await p2.goto(`http://127.0.0.1:${port}/telefono.html`);
  check(await p2.isVisible('#nobt') && await p2.isDisabled('#connetti') && (await p2.textContent('#nobt')).includes('iPhone'), 'senza Web Bluetooth (come su iPhone): avviso chiaro e pulsante spento');
  await browser.close(); server.close();
  console.log(fails ? `${fails} prove fallite` : 'pagina del telefono: tutte le prove passate');
  process.exit(fails ? 1 : 0);
})();
