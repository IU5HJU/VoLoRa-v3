// Prova di site/sysop.js contro i vettori generati dal codice della v2 (tests/sysop/vettori.txt): comando firmato, risposta verificata, risposte alterate e chiave sbagliata rifiutate.
const fs = require('fs');
const path = require('path');
const Sysop = require('../../site/sysop.js');
let fails = 0, checks = 0;
const check = (c, m) => { checks++; if (!c) { fails++; console.log('FALLITO: ' + m); } };
(async () => {
  const lines = fs.readFileSync(path.join(__dirname, 'vettori.txt'), 'utf8').split('\n').filter(Boolean);
  for (const l of lines) {
    const [lhs, rhs] = l.split(' = ');
    const f = lhs.split(' '), r = rhs.split(' ');
    if (f[0] === 'CMD') {
      const wire = await Sysop.buildCommand({ call: f[1], keyHex: f[2], session: +f[3], code: +f[4], param: +f[5], counter: +f[6] });
      check(Sysop.bytesToHex(wire) === r[0], `CMD ${f.slice(1).join(' ')}: ${Sysop.bytesToHex(wire)} invece di ${r[0]}`);
    } else if (f[0] === 'RPL') {
      const got = await Sysop.parseReply(Sysop.hexToBytes(r[0]), f[2]);
      check(!!got === (r[1] === '1'), `RPL ${f[3]}: verifica ${!!got}, attesa ${r[1]}`);
      if (got) check(got.call === f[1] && got.session === +f[3] && got.code === +f[4] && got.result === +f[5] && got.counter === +f[6] && got.data === +f[7], `RPL campi: ${JSON.stringify(got)}`);
    } else if (f[0] === 'RPLBAD' || f[0] === 'RPLKEY') {
      const got = await Sysop.parseReply(Sysop.hexToBytes(r[0]), f[1]);
      check(!!got === (r[1] === '1') && !got, `${f[0]}: la v2 rifiuta, anche il JS`);
    }
  }
  // valori non validi
  const bad = async o => { try { await Sysop.buildCommand(Object.assign({ call: 'IU5HJU', keyHex: '00'.repeat(16), session: 1, code: 1, param: 0, counter: 1 }, o)); return false; } catch (e) { return true; } };
  check(await bad({ call: 'iu5hju' }) && await bad({ call: '' }) && await bad({ call: 'ABCDEFGHI' }), 'nominativi non validi rifiutati');
  check(await bad({ keyHex: '00' }) && await bad({ keyHex: 'zz'.repeat(16) }), 'chiavi non valide rifiutate');
  check(await bad({ session: 0 }) && await bad({ session: 65536 }) && await bad({ code: 0 }) && await bad({ code: 8 }) && await bad({ param: 65536 }) && await bad({ counter: -1 }) && await bad({ counter: 4294967296 }), 'valori fuori campo rifiutati');
  const k = Sysop.newKeyHex();
  check(Sysop.validKeyHex(k) && k !== Sysop.newKeyHex(), 'chiave nuova: 32 caratteri esadecimali, ogni volta diversa');
  check(Sysop.nextSession(65536) === 1 && Sysop.nextSession(0x12345) === 0x2345, 'sessione = contatore a 16 bit, mai 0');
  const rep = await Sysop.parseReply(Sysop.hexToBytes(lines.find(l => l.startsWith('RPL ')).split(' = ')[1].split(' ')[0]), lines.find(l => l.startsWith('RPL ')).split(' ')[2]);
  check(rep && /IZ0RPT: eseguito\. TX accesa, potenza 10 dBm, contatore 1\./.test(Sysop.describeReply(rep)), 'descrizione della risposta: ' + (rep && Sysop.describeReply(rep)));
  console.log(`site/sysop.js: ${checks} controlli, ${fails} falliti`);
  process.exit(fails ? 1 : 0);
})();
