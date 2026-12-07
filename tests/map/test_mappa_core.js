// Prove del nucleo della mappa (site/mappa-core.js e mappa-sim.js), senza browser.
//   node tests/map/test_mappa_core.js
const assert = require('assert');
const C = require('../../site/mappa-core.js');
const S = require('../../site/mappa-sim.js');
let n = 0;
const ok = (c, m) => { assert(c, m); n++; console.log('ok: ' + m); };
const st = C.createState();
S.stations().forEach(s => C.setStation(st, s));

// voce in rete: mobile -> nodo RX -> reflector -> altri nodi TX
let rep = { id: 'a', src: 'M1', hops: ['N1'], internet: true, tx_nodes: ['N2', 'N3'], mode: 'voce' };
let l = C.buildLinks(rep);
ok(l.length === 4, 'voce in rete: 4 tratti');
ok(l[0].medium === 'radio' && l[0].from === 'M1' && l[0].to === 'N1', 'primo tratto radio mobile->nodo');
ok(l.slice(1).every(x => x.medium === 'internet'), 'tutti gli altri tratti via Internet');
ok(l[1].to === 'REFLECTOR' && l[2].from === 'REFLECTOR', 'passa dal reflector');
let r = C.buildRoles(rep);
ok(r.M1 === 'tx' && r.N1 === 'rx' && r.N2 === 'out' && r.N3 === 'out' && r.REFLECTOR === 'net', 'ruoli: tx, rx, out, rete');

// solo radio con un nodo
rep = { id: 'b', src: 'M2', hops: ['N4'], internet: false, mode: 'voce' };
l = C.buildLinks(rep);
ok(l.length === 1 && l[0].medium === 'radio', 'voce solo radio: un tratto');
ok(!C.usesInternet(rep), 'solo radio: nessun Internet');

// V3 indirizzato via due nodi (salti) senza Internet
rep = { id: 'c', src: 'M1', hops: ['N1', 'N2'], internet: false, dst: 'M2', mode: 'v3' };
l = C.buildLinks(rep);
ok(l.length === 3 && l.every(x => x.medium === 'radio') && l[2].to === 'M2', 'V3 con salti: tratte radio fino al destinatario');
ok(C.buildRoles(rep).N1 === 'hop', 'nodo intermedio = ripete');

// V3 via nodo e Internet fino al destinatario
rep = { id: 'd', src: 'M1', hops: ['N1'], internet: true, tx_nodes: ['N3'], dst: 'M3', dst_node: 'N3', mode: 'v3' };
l = C.buildLinks(rep);
ok(l.map(x => x.medium).join() === 'radio,internet,internet,radio', 'V3 via Internet: radio,internet,internet,radio');
ok(l[3].from === 'N3' && l[3].to === 'M3', 'ultimo tratto radio nodo->destinatario');

// nodo RX che e' anche TX: nessun tratto reflector->se stesso
rep = { id: 'e', src: 'M1', hops: ['N1'], internet: true, tx_nodes: ['N1', 'N2'], mode: 'voce' };
ok(C.buildLinks(rep).filter(x => x.from === 'REFLECTOR' && x.to === 'N1').length === 0, 'il nodo RX non riceve il proprio traffico dal reflector');

// stato: avvio, fine, ruolo, riferimenti sconosciuti
const ev = C.startReport(st, { id: 'f', src: 'M1', hops: ['N1', 'XX'], internet: false, mode: 'voce' });
ok(ev.links.every(x => st.stations[x.from] && st.stations[x.to]), 'tratti con stazioni sconosciute scartati');
ok(C.roleOf(st, 'M1') === 'tx', 'ruolo attivo durante la trasmissione');
C.endReport(st, 'f');
ok(C.roleOf(st, 'M1') === null && ev.ended, 'ruolo azzerato a fine trasmissione');

// locatore: valori noti (Firenze circa JN53, Roma JN61, Greenwich IO91)
ok(C.locator(43.78, 11.25).slice(0, 4) === 'JN53', 'locatore Firenze JN53');
ok(C.locator(51.4778, -0.0014).slice(0, 4) === 'IO91', 'locatore Greenwich IO91');
ok(C.locator(41.9, 12.5).slice(0, 4) === 'JN61', 'locatore Roma JN61');
ok(C.locator(43.78, 11.25).length === 6, 'locatore a 6 caratteri');

// distanza Firenze-Prato circa 15 km
const d = C.distKm(st.stations.N1, st.stations.N2);
ok(d > 14 && d < 22, 'distanza Firenze-Prato ' + d.toFixed(1) + ' km');

// simulatore: ripetibile col seme e coerente
function run(seed) { const s = S.create({ seed }); const out = []; for (let i = 0; i < 400; i++) out.push(...s.step(500).started); return out; }
const a = run(7), b = run(7), c2 = run(8);
ok(a.length > 20, 'il simulatore produce trasmissioni (' + a.length + ')');
ok(JSON.stringify(a) === JSON.stringify(b), 'stesso seme, stessi rapporti');
ok(JSON.stringify(a) !== JSON.stringify(c2), 'seme diverso, rapporti diversi');
const known = new Set(S.stations().map(x => x.id));
ok(a.every(x => C.buildLinks(x).every(t => known.has(t.from) && known.has(t.to))), 'ogni tratto del simulatore usa stazioni note');
ok(a.some(x => x.internet) && a.some(x => !x.internet) && a.some(x => x.mode === 'v3' && x.internet), 'mix di tratte radio, Internet e V3 via Internet');
ok(a.every(x => !x.internet || x.hops.length), 'ogni tratta Internet ha un nodo che entra in rete');

// qualita' per tratto: il simulatore la fornisce e il nucleo la attacca ai tratti
const withQ = a.find(x => x.internet);
const evq = C.startReport(st, withQ);
ok(evq.links.every(x => x.q), 'ogni tratto ha la sua qualita\' (radio: RSSI/SNR, Internet: persi/totale)');
ok(evq.links.filter(x => x.medium === 'radio').every(x => typeof x.q.rssi === 'number' && x.q.rssi < -60 && typeof x.q.snr === 'number'), 'tratti radio: RSSI e SNR');
ok(evq.links.filter(x => x.medium === 'internet').every(x => x.q.lost >= 0 && x.q.total > 0 && x.q.lost <= x.q.total), 'tratti Internet: persi <= totale');
C.endReport(st, withQ.id);

// replay: con una trasmissione scelta contano solo i suoi ruoli
const e1 = C.startReport(st, { id: 'r1', src: 'M1', hops: ['N1'], internet: true, tx_nodes: ['N2'], mode: 'voce' });
const e2 = C.startReport(st, { id: 'r2', src: 'M2', hops: ['N4'], internet: false, mode: 'voce' });
st.selected = e2;
ok(C.roleOf(st, 'M2') === 'tx' && C.roleOf(st, 'M1') === null, 'replay: ruoli solo della trasmissione scelta');
st.selected = null;
ok(C.roleOf(st, 'M1') === 'tx', 'fine replay: tornano i ruoli in diretta');
C.endReport(st, 'r1'); C.endReport(st, 'r2');

// vista locale di un telefono senza Internet
const me = { lat: 43.76, lon: 11.12 };
let lr = C.localReport({ id: 'l1', src: 'M1', hops: ['N1'], internet: true, tx_nodes: ['N2', 'N3'], dst: 'M3', dst_node: 'N3', mode: 'v3' }, st.stations, me, 15);
ok(lr && !lr.internet && lr.tx_nodes.length === 0 && lr.dst === null, 'vista locale: niente Internet, nodi in uscita ne\' destinatario via rete');
ok(C.buildLinks(lr).length === 1 && C.buildLinks(lr)[0].medium === 'radio', 'vista locale: solo il tratto radio');
ok(lr.heard.indexOf('M1') >= 0 && lr.heard.indexOf('N1') >= 0, 'vista locale: stazioni sentite');
ok(C.localReport({ id: 'l2', src: 'M4', hops: ['N4'], internet: false, mode: 'voce' }, st.stations, me, 15) === null, 'vista locale: fuori portata = non si sente');
lr = C.localReport({ id: 'l3', src: 'M1', hops: ['N1'], internet: false, dst: 'M2', mode: 'v3' }, st.stations, me, 15);
ok(lr.dst === 'M2', 'vista locale: V3 solo radio mantiene il destinatario');
{ const l = C.fromLocator('JN53ml'); ok(l && Math.abs(l.lat - 43.479) < 0.01 && Math.abs(l.lon - 11.04) < 0.01, 'locatore JN53ml -> coordinate');
  ok(C.fromLocator('ZZ99') === null, 'locatore non valido -> null');
  const g = C.decodePos7([1, 0xD4, 0xCC, 0xCD, 0x88, 0x00, 0x00]); ok(g && g.pos === 'GPS' && g.lon > 11 && g.lon < 12, 'posizione GPS a 24 bit decodificata');
  const q = C.decodePos7([0].concat(Array.from(Buffer.from('JN53ml')))); ok(q && q.pos === 'QTH', 'posizione a locatore decodificata');
  const A = require('../../site/mappa-app.js'); const bb = A.boundsFor([{ lat: 43.8, lon: 11.2 }, { lat: 43.95, lon: 11.3 }]);
  ok(bb[0][0] === 43.8 && bb[1][1] === 11.3, 'inquadratura: riquadro dei partecipanti');
  const b1 = A.boundsFor([{ lat: 43.8, lon: 11.2 }], 0.01); ok(b1[1][0] - b1[0][0] > 0.009, 'inquadratura: un solo punto ha comunque un margine'); }
{ const rub = C.parseRubrica(JSON.stringify({ formato: 'vl-rubrica-1', zona: 'Toscana', nodi: [{ call: 'i0aaa-n1', lat: 43.78, lon: 11.25 }, { call: 'X', lat: 99, lon: 0 }, { call: '<b>', lat: 1, lon: 1 }, { lat: 1, lon: 1 }] }));
  ok(rub && rub.nodi.length === 1 && rub.nodi[0].call === 'I0AAA-N1' && rub.zona === 'Toscana', 'rubrica: si tengono solo i nodi validi');
  ok(C.lookupCall(rub, 'I0aaa-N1').lat === 43.78 && C.lookupCall(rub, 'ZZ') === null, 'rubrica: ricerca per nominativo');
  ok(C.parseRubrica('non json') === null && C.parseRubrica('{"formato":"altro","nodi":[]}') === null, 'rubrica: file sbagliato rifiutato'); }
console.log('\n' + n + ' verifiche superate');
