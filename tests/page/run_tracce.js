// Prove della logica delle tracce (site/mappa-tracce.js): punti, finestra, sfumatura (solo i punti nella finestra), salvataggio e caricamento controllato. Senza browser.
const T = require('../../site/mappa-tracce.js');
let fail = 0, n = 0;
const check = (c, m) => { n++; if (!c) { fail++; console.log('FALLITO: ' + m); } else console.log('ok: ' + m); };
const t0 = 1_800_000_000_000, MIN = 60000;

let s = T.create({ windowMs: 3600000 });
check(s.add('io', 43.8749, 11.0523, t0), 'il primo punto si aggiunge');
check(!s.add('io', 43.87491, 11.0523, t0 + 5000), 'a meno di 10 m e meno di un minuto: non si aggiunge');
check(s.add('io', 43.87491, 11.0523, t0 + 61000), 'fermo ma passato un minuto: si aggiunge (la stazione c\'e\' ancora)');
check(s.add('io', 43.8760, 11.0523, t0 + 70000), 'spostamento di 120 m: si aggiunge');
check(!s.add('io', 43.8770, 11.0523, t0 + 10000), 'un punto fuori ordine (piu\' vecchio dell\'ultimo) si scarta');
check(s.add('ik5pwr', 43.9, 11.1, t0 + 80000) && s.count() === 4, 'una seconda stazione ha la sua traccia (4 punti in tutto)');
check(!s.add('', 43.9, 11.1, t0) && !s.add('X', 91, 11, t0) && !s.add('X', 43, 181, t0) && !s.add('X', NaN, 11, t0) && !s.add('X', 43, 11, NaN), 'nominativo vuoto o punto fuori dal mondo: scartato');
check(Object.keys(s.visible(t0 + 100000)).sort().join() === 'IK5PWR,IO', 'i nominativi si tengono in maiuscolo');

// finestra
const v = s.visible(t0 + 61 * MIN);
check(v.IO && v.IO.length === 2 && v.IK5PWR && v.IK5PWR.length === 1, 'dopo 61 minuti resta solo quello degli ultimi 60 minuti (io: 2 punti su 3, IK5PWR: 1)');
check(!s.visible(t0 + 3 * 3600000).IO, 'dopo 3 ore nessun punto visibile');
s.prune(t0 + 3 * 3600000);
check(s.count() === 0, 'prune toglie i punti fuori finestra e le stazioni senza punti');
s.setWindow(0);
s.add('io', 43.8, 11.0, t0); s.add('io', 43.9, 11.0, t0 + 1000);
s.prune(t0 + 99 * 3600000);
check(s.count() === 2 && s.visible(t0 + 99 * 3600000).IO.length === 2, 'con «sempre» non si toglie nulla');

// limiti
s = T.create({ windowMs: 0 });
for (let i = 0; i < T.MAX_POINTS + 50; i++) s.add('io', 43 + i * 0.001, 11, t0 + i * MIN);
check(s.count() === T.MAX_POINTS, 'al massimo ' + T.MAX_POINTS + ' punti per stazione');
s = T.create({ windowMs: 0 });
let ok = 0; for (let i = 0; i < 60; i++) if (s.add('S' + i, 43, 11, t0)) ok++;
check(ok === 40, 'al massimo 40 stazioni tracciate (' + ok + ')');

// salvataggio e caricamento
s = T.create({ windowMs: 3600000 });
s.add('io', 43.8, 11.0, t0); s.add('io', 43.81, 11.0, t0 + MIN); s.add('ik5pwr', 43.9, 11.1, t0);
const txt = JSON.stringify(s.toJSON());
const r = T.create({ windowMs: 3600000 });
check(r.load(txt) === 3 && r.count() === 3, 'salvataggio e caricamento: 3 punti tornano');
const bad = T.create({});
check(bad.load('non json') === 0 && bad.load('{"formato":"altro"}') === 0 && bad.load(null) === 0 && bad.load('{"formato":"vl-tracce-1","tracce":{"A":"x","B":[{"lat":"a"},null,{"lat":43,"lon":11,"t":5}]}}') === 1, 'dati rovinati: niente errori, si tiene solo il punto valido');
console.log(fail ? `tracce: ${fail} falliti su ${n}` : 'tracce: tutte le prove passate');
process.exit(fail ? 1 : 0);
