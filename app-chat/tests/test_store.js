// Prove della MEMORIA dei messaggi (web/store.js) e delle regole delle chat (web/routing.js) in Node, con un IndexedDB finto (fake-indexeddb). Nessuna rete.
//   node tests/test_store.js
require('fake-indexeddb/auto');
const path = require('path');
const R = require(path.join(__dirname, '..', 'web', 'routing.js'));
const Store = require(path.join(__dirname, '..', 'web', 'store.js'));
let fails = 0, n = 0;
const check = (c, m) => { n++; if (!c) { fails++; console.log('FALLITO: ' + m); } };
const bytes = (len, seed) => { const u = new Uint8Array(len); let s = seed || 1; for (let i = 0; i < len; i++) { s = (s * 1103515245 + 12345) & 0x7fffffff; u[i] = s >> 8 & 255; } return u; };
const same = (a, b) => { const x = new Uint8Array(a), y = new Uint8Array(b); if (x.length !== y.length) return false; for (let i = 0; i < x.length; i++) if (x[i] !== y[i]) return false; return true; };
let dbn = 0; const fresh = (extra) => Store.open(Object.assign({ name: 'prova' + (++dbn) }, extra || {}));

(async () => {
  // ---- regole delle chat
  check(R.chatKey('in', 'iz5fsn', 'IU5HJU') === 'IZ5FSN', 'diretto a me: chat del mittente (maiuscolo)');
  check(R.chatKey('in', 'IK5PWR', 'CQ') === 'CQ' && R.chatKey('in', 'IK5PWR', '') === 'CQ', 'a tutti: una sola chat CQ');
  check(R.chatKey('out', 'IU5HJU', 'iz5fsn') === 'IZ5FSN' && R.chatKey('out', 'IU5HJU', 'CQ') === 'CQ' && R.chatKey('out', 'IU5HJU', '') === 'CQ', 'inviato: chat del destinatario o CQ');
  check(R.chatKey('in', 'IU5HJU/P', 'IU5HJU') === 'IU5HJU/P' && R.chatKey('in', 'IU5HJU', 'IU5HJU') !== R.chatKey('in', 'IU5HJU/P', 'IU5HJU'), 'IU5HJU/P e IU5HJU sono chat diverse');
  check(R.chatKind('CQ') === 'cq' && R.chatKind('IU5SEK/N') === 'node' && R.chatKind('IZ5FSN') === 'peer', 'tipi di chat');
  check(R.chatName('CQ') === 'CQ \u00b7 tutti' && R.chatName('IZ5FSN') === 'IZ5FSN', 'nomi delle chat (il nominativo si vede sempre)');
  check(R.chatKey('in', '', 'IU5HJU') === 'CQ', 'mittente sconosciuto: non si perde, resta in CQ');
  check(R.dedupeKey('iz5fsn', 0xABCDEF01, 4500) === 'IZ5FSN|abcdef01|4500', 'chiave anti-doppione: mittente + CRC32 + dimensione');

  // ---- aggiungere e leggere
  let T = 1000000; const s = await fresh({ now: () => ++T });
  const v = bytes(4500, 7);
  const a = await s.addMessage({ dir: 'in', kind: 'voice', from: 'iz5fsn', to: 'iu5hju', dur: 30, crc: 0x1234abcd, meta: { rung: 7, rssi: -118, snr: 6 } }, v);
  check(a.id > 0 && !a.dup && a.chat === 'IZ5FSN', 'un vocale ricevuto finisce nella chat del mittente');
  const m = await s.getMessage(a.id);
  check(m.state === 'received' && m.read === false && m.size === 4500 && m.meta.rssi === -118 && m.from === 'IZ5FSN', 'stato, non letto, dimensione e rapporto di segnale salvati');
  check(same(await s.getData(a.id), v), 'il contenuto (4 500 byte) torna identico');
  const t1 = await s.addMessage({ dir: 'out', kind: 'text', to: 'IZ5FSN', text: 'Arrivo tra 10 minuti' });
  check(t1.chat === 'IZ5FSN', 'un testo inviato va nella chat del destinatario');
  const cq = await s.addMessage({ dir: 'in', kind: 'text', from: 'IK5PWR', to: 'CQ', text: 'CQ da Montelupo' });
  check(cq.chat === 'CQ', 'un messaggio a tutti va in CQ');
  const chats = await s.listChats();
  check(chats.length === 2 && chats[0].id === 'CQ' && chats[1].id === 'IZ5FSN', 'elenco: la chat piu\' recente per prima');
  const iz = chats.find(c => c.id === 'IZ5FSN'); const cqc = chats.find(c => c.id === 'CQ');
  check(iz.unread === 1 && cqc.unread === 1, 'non letti: 1 e 1 (l\'inviato non conta)');
  check(iz.preview === 'Arrivo tra 10 minuti' && cqc.preview === 'CQ da Montelupo', 'anteprima dell\'ultimo messaggio');
  const ms = await s.listMessages('IZ5FSN');
  check(ms.length === 2 && ms[0].kind === 'voice' && ms[1].kind === 'text', 'i messaggi della chat in ordine di ora');

  // ---- letto, bozza
  await s.markRead('IZ5FSN');
  const c2 = (await s.listChats()).find(c => c.id === 'IZ5FSN'); const m2 = await s.getMessage(a.id);
  check(c2.unread === 0 && m2.read === true, 'aprendo la chat i non letti si azzerano');
  await s.setDraft('IZ5FSN', 'ciao, sei'); check(await s.getDraft('IZ5FSN') === 'ciao, sei', 'la bozza si salva'); await s.setDraft('IZ5FSN', ''); check(await s.getDraft('IZ5FSN') === '', 'bozza vuota = cancellata');

  // ---- stati
  const o = await s.addMessage({ dir: 'out', kind: 'voice', to: 'IZ5FSN', dur: 12 }, bytes(1800, 3));
  check((await s.getMessage(o.id)).state === 'queued', 'un messaggio nasce «in coda»');
  await s.updateMessage(o.id, { state: 'sending', meta: { progress: 40 } });
  const so = await s.getMessage(o.id); check(so.state === 'sending' && so.meta.progress === 40, 'cambio di stato con l\'avanzamento');
  await s.updateMessage(o.id, { meta: { rung: 7 } }); check((await s.getMessage(o.id)).meta.progress === 40 && (await s.getMessage(o.id)).meta.rung === 7, 'i metadati si fondono, non si sostituiscono');
  let errNo = false; try { await s.updateMessage(99999, { state: 'x' }); } catch (e) { errNo = true; } check(errNo, 'aggiornare un messaggio inesistente da' + ' errore');

  // ---- l'app si chiude a meta' invio: «interrotto»
  s.close();
  const s2 = await Store.open({ name: 'prova' + dbn, now: () => ++T });
  check((await s2.getMessage(o.id)).state === 'interrupted', 'dopo la chiusura «in invio» diventa «interrotto»');
  check((await s2.getMessage(a.id)).state === 'received' && same(await s2.getData(a.id), v), 'quello che c\'era resta, contenuti compresi (la memoria sopravvive alla riapertura)');

  // ---- doppioni
  const d1 = await s2.addMessage({ dir: 'in', kind: 'image', from: 'IK5PWR', to: 'IU5HJU', crc: 0xdeadbeef, ts: T + 10 }, bytes(9000, 5));
  const d2 = await s2.addMessage({ dir: 'in', kind: 'image', from: 'ik5pwr', to: 'IU5HJU', crc: 0xdeadbeef, ts: T + 60000 }, bytes(9000, 5));
  check(!d1.dup && d2.dup && d2.id === d1.id, 'la stessa immagine (mittente, CRC32, dimensione) entro 10 minuti e\' un doppione');
  const d3 = await s2.addMessage({ dir: 'in', kind: 'image', from: 'IK5PWR', to: 'IU5HJU', crc: 0xdeadbeef, ts: T + 11 * 60000 }, bytes(9000, 5));
  check(!d3.dup, 'dopo piu\' di 10 minuti e\' un messaggio nuovo (rimandata di proposito)');
  const d4 = await s2.addMessage({ dir: 'in', kind: 'image', from: 'IK5PWR', to: 'IU5HJU', crc: 0x11111111, ts: T + 100 }, bytes(9000, 6));
  check(!d4.dup, 'CRC diverso: non e\' un doppione');
  check((await s2.listMessages('IK5PWR')).length === 3, 'nella chat restano 3 messaggi (non 4)');

  // ---- immagine che si affina
  const im = await s2.addMessage({ dir: 'in', kind: 'image', from: 'IU5SEK/N', to: 'IU5HJU', state: 'partial', meta: { levels: { got: 1, total: 3 } } }, bytes(3000, 9));
  await s2.putData(im.id, bytes(10000, 9)); await s2.updateMessage(im.id, { state: 'received', meta: { levels: { got: 3, total: 3 } } });
  const imm = await s2.getMessage(im.id); check(imm.size === 10000 && imm.state === 'received' && imm.meta.levels.got === 3 && (await s2.getData(im.id)).byteLength === 10000, 'un\'immagine a livelli si aggiorna (contenuto e stato)');
  check((await s2.listChats()).find(c => c.id === 'IU5SEK/N').kind === 'node', 'il nodo ha il suo tipo di chat');

  // ---- contenuti grandi e uso della memoria
  const big = bytes(64 * 1024, 11); const bg = await s2.addMessage({ dir: 'out', kind: 'file', to: 'IZ5FSN', name: 'programma.pdf', mime: 'application/pdf' }, big);
  check(same(await s2.getData(bg.id), big), 'un file da 64 kB torna identico');
  const u = await s2.usage(); check(u.messages >= 8 && u.bytes >= 64 * 1024 + 4500, 'uso: ' + u.messages + ' messaggi, ' + u.bytes + ' byte');
  let bad = false; try { await s2.addMessage({ dir: 'out', kind: 'file', to: 'X' }, 'testo'); } catch (e) { bad = true; } check(bad, 'un contenuto che non e\' ArrayBuffer/Uint8Array viene rifiutato');

  // ---- esportazione e importazione
  const txt = await s2.exportAll();
  const j = JSON.parse(txt); check(j.format === 'vl-chat-export-1' && j.messages.length === u.messages, 'l\'esportazione contiene tutti i messaggi');
  const s3 = await fresh({ now: () => ++T });
  const imp = await s3.importAll(txt);
  check(imp.added === u.messages && imp.skipped === 0, 'importazione in una memoria vuota: ' + imp.added + ' aggiunti');
  const u3 = await s3.usage(); check(u3.messages === u.messages && u3.bytes === u.bytes, 'stessi messaggi e stessi byte dopo l\'importazione');
  const ch3 = (await s3.listChats()).map(c => c.id).sort().join(','), ch2 = (await s2.listChats()).map(c => c.id).sort().join(',');
  check(ch3 === ch2, 'le stesse chat');
  const k3 = await s3.listMessages('IZ5FSN'); const first = k3.find(x => x.kind === 'voice');
  check(first && same(await s3.getData(first.id), v), 'un vocale importato ha lo stesso contenuto');
  const imp2 = await s3.importAll(txt); check(imp2.added === 0 && imp2.skipped === u.messages, 'importare due volte lo stesso file non crea doppioni');
  let bj = false; try { await s3.importAll('non e\' json'); } catch (e) { bj = true; } check(bj, 'un file non valido viene rifiutato'); bj = false; try { await s3.importAll('{"format":"altro","messages":[]}'); } catch (e) { bj = true; } check(bj, 'un\'altra esportazione viene rifiutata');

  // ---- cancellare
  await s2.deleteMessage(bg.id); check((await s2.getMessage(bg.id)) === undefined && (await s2.getData(bg.id)) === undefined, 'si cancella un messaggio e il suo contenuto');
  const nIK = (await s2.listChats()).find(c => c.id === 'IK5PWR').unread; check(nIK === 3, 'i non letti della chat restano coerenti (3)');
  await s2.deleteChat('IK5PWR'); check(!(await s2.listChats()).some(c => c.id === 'IK5PWR') && (await s2.listMessages('IK5PWR')).length === 0 && (await s2.getData(d1.id)) === undefined, 'si cancella una chat intera, contenuti compresi');
  await s2.deleteAll(); const u0 = await s2.usage(); check(u0.messages === 0 && (await s2.listChats()).length === 0, 'si cancella tutto');
  check((await s3.usage()).messages === u.messages, 'le altre memorie non cambiano');

  // ---- tanti messaggi
  const s4 = await fresh({ now: () => ++T }); const t0 = Date.now();
  for (let i = 0; i < 500; i++) await s4.addMessage({ dir: i % 2 ? 'in' : 'out', kind: 'text', from: 'IZ5FSN', to: i % 2 ? 'IU5HJU' : 'IZ5FSN', text: 'messaggio ' + i, ts: 2000000 + i });
  const all = await s4.listMessages('IZ5FSN'); check(all.length === 500 && all[0].text === 'messaggio 0' && all[499].text === 'messaggio 499', '500 messaggi in una chat, in ordine');
  const last50 = await s4.listMessages('IZ5FSN', { before: 2000000 + 499, limit: 50 }); check(last50.length === 50, 'lettura a pagine (limite 50)');
  console.log('  500 messaggi scritti e riletti in ' + (Date.now() - t0) + ' ms (IndexedDB finto: solo indicativo)');

  console.log(fails ? 'FALLITE: ' + fails + ' su ' + n : 'memoria dei messaggi: ' + n + ' controlli, tutte le prove passate');
  process.exit(fails ? 1 : 0);
})().catch(e => { console.log('ERRORE: ' + (e && e.stack || e)); process.exit(1); });
