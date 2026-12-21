// Prova della MEMORIA con un browser vero (Chromium) e il vero IndexedDB, SENZA rete: i messaggi sopravvivono al ricaricamento della pagina e alla chiusura e riapertura dell'app
// (profilo persistente), con contenuti e stati. Ogni richiesta di rete e' bloccata.
//   node tests/run_store_browser.js
const { chromium } = require('playwright');
const fs = require('fs'), os = require('os'), path = require('path');
let fails = 0;
const check = (c, m) => { if (!c) { console.log('FALLITO: ' + m); fails++; } else console.log('ok: ' + m); };
const url = 'file://' + path.resolve(__dirname, '..', 'web', 'index.html');
const prof = fs.mkdtempSync(path.join(os.tmpdir(), 'vlchat-'));
const net = [];
async function launch() {
  const ctx = await chromium.launchPersistentContext(prof, Object.assign({ viewport: { width: 390, height: 780 }, offline: true }, process.env.PW_CHANNEL ? { channel: process.env.PW_CHANNEL } : {}));
  await ctx.route('**/*', route => { const u = route.request().url(); if (u.startsWith('file:') || u.startsWith('data:') || u.startsWith('about:') || u.startsWith('blob:')) route.continue(); else { net.push(u); route.abort(); } });
  const page = ctx.pages()[0] || await ctx.newPage(); const errs = []; page.on('pageerror', e => errs.push(String(e)));
  await page.goto(url);
  return { ctx, page, errs };
}
(async () => {
  let { ctx, page, errs } = await launch();
  check(await page.evaluate(() => typeof VLStore === 'object' && typeof VLRouting === 'object'), 'store.js e routing.js sono caricati dalla pagina');
  const r1 = await page.evaluate(async () => {
    const s = await VLStore.open({ name: 'prova-reale' });
    await s.deleteAll();
    const v = new Uint8Array(4500); for (let i = 0; i < v.length; i++) v[i] = (i * 7 + 3) & 255;
    const a = await s.addMessage({ dir: 'in', kind: 'voice', from: 'IZ5FSN', to: 'IU5HJU', dur: 30, crc: 12345, meta: { rung: 7, rssi: -118 } }, v);
    const b = await s.addMessage({ dir: 'out', kind: 'text', to: 'IZ5FSN', text: 'Arrivo tra 10 minuti', state: 'sending' });
    await s.setDraft('IZ5FSN', 'bozza');
    const ok = await s.persist();
    s.close();
    return { a: a.id, b: b.id, persist: ok };
  });
  check(r1.a > 0 && r1.b > 0, 'due messaggi scritti nell\'IndexedDB del browser');
  await page.reload();
  const r2 = await page.evaluate(async () => {
    const s = await VLStore.open({ name: 'prova-reale' });
    const chats = await s.listChats(); const ms = await s.listMessages('IZ5FSN'); const d = await s.getData(ms.find(m => m.kind === 'voice').id);
    const u = new Uint8Array(d); let okb = u.length === 4500; for (let i = 0; i < u.length; i++) if (u[i] !== ((i * 7 + 3) & 255)) okb = false;
    const out = { chats: chats.length, msgs: ms.map(m => m.kind + ':' + m.state), bytes: okb, draft: await s.getDraft('IZ5FSN'), unread: chats[0].unread };
    s.close(); return out;
  });
  check(r2.chats === 1 && r2.msgs.length === 2 && r2.bytes && r2.draft === 'bozza' && r2.unread === 1, 'dopo il ricaricamento della pagina: chat, messaggi, contenuto (4 500 byte) e bozza ci sono');
  check(r2.msgs.includes('text:interrupted'), 'quello che era «in invio» e\' diventato «interrotto»');
  await ctx.close();
  ({ ctx, page, errs } = await launch());           // chiusura e riapertura dell'app: stesso profilo
  const r3 = await page.evaluate(async () => { const s = await VLStore.open({ name: 'prova-reale' }); const u = await s.usage(); const t = await s.exportAll(); s.close(); return { u, len: t.length }; });
  check(r3.u.messages === 2 && r3.u.bytes === 4500 + 'Arrivo tra 10 minuti'.length * 0, 'dopo aver chiuso e riaperto il browser i messaggi ci sono ancora: ' + JSON.stringify(r3.u));
  check(r3.len > 6000, 'l\'esportazione funziona nel browser vero (' + r3.len + ' caratteri)');
  const r4 = await page.evaluate(async () => { const s = await VLStore.open({ name: 'prova-reale' }); const t = await s.exportAll(); await s.deleteAll(); const z = await s.usage(); const imp = await s.importAll(t); const u = await s.usage(); s.close(); return { z, imp, u }; });
  check(r4.z.messages === 0 && r4.imp.added === 2 && r4.u.messages === 2, 'cancella tutto e reimporta il file: tornano i 2 messaggi');
  check(net.length === 0, 'NESSUNA richiesta di rete tentata' + (net.length ? ': ' + net.join(' | ') : ''));
  check(errs.length === 0, 'nessun errore nella pagina' + (errs.length ? ': ' + errs.join(' | ') : ''));
  await ctx.close(); fs.rmSync(prof, { recursive: true, force: true });
  console.log(fails ? 'FALLITE: ' + fails : 'memoria nel browser vero, senza Internet: tutte le prove passate'); process.exit(fails ? 1 : 0);
})();
