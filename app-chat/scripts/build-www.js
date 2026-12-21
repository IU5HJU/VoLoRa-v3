// Prepara la cartella www dell'app VoLoRa Chat: per ora copia web/ cosi' com'e' (nessuna dipendenza). Il Bluetooth e il resto arriveranno a piccoli passi.
//   node scripts/build-www.js
const fs = require('fs');
const path = require('path');
const root = path.resolve(__dirname, '..');
const web = path.join(root, 'web');
const www = path.join(root, 'www');
fs.rmSync(www, { recursive: true, force: true });
fs.cpSync(web, www, { recursive: true });
console.log('www pronta: ' + fs.readdirSync(www).map(f => f + ' ' + fs.statSync(path.join(www, f)).size).join(', '));
