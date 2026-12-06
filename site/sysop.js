// Sysop nell'app (03/12/2026): il telefono genera e firma i comandi del Sysop della V2 (modo 5, codici 1-7) e ne verifica le risposte; la scheda li trasmette tali e quali in voce V2.
// Formato IDENTICO a third_party/VoLoRa-v2/lib/voicecore/sysop.cpp e packet.cpp (non modificati); provato contro il codice della v2 (tests/sysop/gen_sysop_vectors.cpp, tests/sysop/vettori.txt).
//   comando  [0x25][sessione 2][seq 0][flag 0x0B][lunghezza nominativo][nominativo][codice][parametro 2][contatore 4][firma 8]
//   risposta [0x25][sessione 2][seq 0][flag][lunghezza][nominativo del ripetitore][0x80|codice][esito][contatore 4][dati 4][firma 8]
//   firma    HMAC-SHA256 con la chiave di 16 byte (32 caratteri esadecimali) di tutto il pacchetto tranne gli ultimi 8 byte, troncata a 8 byte.
(function (root) {
  'use strict';
  const Sysop = {};
  Sysop.CODES = { STATO: 1, SPEGNI: 2, RIACCENDI: 3, SPEGNI_MIN: 4, RIAVVIA: 5, IDENTIFICA: 6, POTENZA: 7, AGGIORNA: 8, RUOLO: 9, APRS: 10, STATO_SD: 11 };      // 8-11: comandi del NODO V3 (06/12/2026), stesso pacchetto firmato della v2
  Sysop.RESULTS = { 0: 'eseguito', 1: 'parametro fuori limiti', 2: 'comando sconosciuto', 3: 'non consentito', 4: 'contatore troppo basso (ci si risincronizza)' };
  Sysop.MAX_OFF_MIN = 1440;

  Sysop.hexToBytes = h => { const a = new Uint8Array(h.length / 2); for (let i = 0; i < a.length; i++) a[i] = parseInt(h.substr(2 * i, 2), 16); return a; };
  Sysop.bytesToHex = b => Array.from(b, x => x.toString(16).padStart(2, '0')).join('');
  Sysop.validKeyHex = h => typeof h === 'string' && /^[0-9a-fA-F]{32}$/.test(h);
  Sysop.validCall = c => typeof c === 'string' && /^[A-Z0-9\/]{1,8}$/.test(c);
  // chiave nuova: 16 byte casuali = 32 caratteri esadecimali
  Sysop.newKeyHex = () => { const a = new Uint8Array(16); (root.crypto || globalThis.crypto).getRandomValues(a); return Sysop.bytesToHex(a); };

  async function hmac(keyBytes, msg) {
    const subtle = (root.crypto || globalThis.crypto).subtle;
    const k = await subtle.importKey('raw', keyBytes, { name: 'HMAC', hash: 'SHA-256' }, false, ['sign']);
    return new Uint8Array(await subtle.sign('HMAC', k, msg));
  }

  // comando firmato (Uint8Array del pacchetto V2 pronto da trasmettere). Eccezione se i valori non sono validi.
  Sysop.buildCommand = async function ({ call, keyHex, session, code, param, counter }) {
    if (!Sysop.validCall(call)) throw new Error('nominativo non valido');
    if (!Sysop.validKeyHex(keyHex)) throw new Error('chiave non valida (32 caratteri esadecimali)');
    if (!Number.isInteger(session) || session < 1 || session > 0xFFFF) throw new Error('sessione non valida');
    if (!Number.isInteger(code) || code < 1 || code > 11) throw new Error('codice non valido');
    if (!Number.isInteger(param) || param < 0 || param > 0xFFFF) throw new Error('parametro non valido');
    if (!Number.isInteger(counter) || counter < 0 || counter > 0xFFFFFFFF) throw new Error('contatore non valido');
    const cs = Array.from(call, ch => ch.charCodeAt(0));
    const msg = new Uint8Array([0x25, session >> 8, session & 255, 0, 0x0B, cs.length, ...cs, code, param >> 8, param & 255, (counter >>> 24) & 255, (counter >>> 16) & 255, (counter >>> 8) & 255, counter & 255]);
    const mac = await hmac(Sysop.hexToBytes(keyHex), msg);
    const wire = new Uint8Array(msg.length + 8);
    wire.set(msg, 0); wire.set(mac.subarray(0, 8), msg.length);
    return wire;
  };

  // risposta di un ripetitore: null se non e' una risposta Sysop ben formata o se la firma non torna (come parseSysopReply della v2)
  Sysop.parseReply = async function (wire, keyHex) {
    if (!(wire instanceof Uint8Array) || wire.length < 6 + 18 || (wire[0] >> 4) !== 2 || (wire[0] & 15) !== 5) return null;
    const flags = wire[4];
    if (!(flags & 0x08) || (flags & 0x60)) return null;             // nominativo presente, niente posizione ne' totale
    const cl = wire[5];
    if (cl < 1 || cl > 8 || wire.length !== 6 + cl + 18) return null;
    const p = 6 + cl;
    if (!(wire[p] & 0x80)) return null;                              // e' un comando, non una risposta
    if (!Sysop.validKeyHex(keyHex)) return null;
    const call = String.fromCharCode(...wire.subarray(6, 6 + cl));
    const mac = await hmac(Sysop.hexToBytes(keyHex), wire.subarray(0, wire.length - 8));
    let d = 0;
    for (let i = 0; i < 8; i++) d |= mac[i] ^ wire[wire.length - 8 + i];
    if (d !== 0) return null;
    const rd32 = o => ((wire[o] << 24) | (wire[o + 1] << 16) | (wire[o + 2] << 8) | wire[o + 3]) >>> 0;
    const data = rd32(p + 6);
    return { call, session: (wire[1] << 8) | wire[2], code: wire[p] & 0x7F, result: wire[p + 1], counter: rd32(p + 2), data,
             off: (data >>> 24) & 255, power: (data >>> 16) & 255, minutes: data & 0xFFFF };
  };

  // testo per l'operatore
  Sysop.describeReply = r => {
    const res = Sysop.RESULTS[r.result] || ('esito ' + r.result);
    if (r.code === 8) return `${r.call}: ${res}. Versione in funzione ${r.data >>> 16}, nell'appoggio OTA ${(r.data & 0xFFFF) || 'nessuna'}, contatore ${r.counter}.`;
    if (r.code === 9) return `${r.call}: ${res}. Ruolo ${(r.data & 255) === 1 ? 'gateway' : 'pappagallo'}, contatore ${r.counter}.`;
    if (r.code === 10) return `${r.call}: ${res}. Posizione APRS ${(r.data & 0xFFFF) === 0 ? 'spenta' : 'ogni ' + (r.data & 0xFFFF) + ' minuti'}, contatore ${r.counter}.`;
    if (r.code === 11) { const f = r.data >>> 24; return `${r.call}: ${res}. SD ${f & 1 ? 'presente' : 'assente'}, area OTA ${f & 2 ? 'pronta' : 'da creare'}, immagine nell'appoggio ${f & 4 ? 'valida' : 'nessuna'}, archivio libero ${r.data & 0xFFFFFF} MB, contatore ${r.counter}.`; }
    const stato = r.off ? (r.minutes === 0xFFFF ? 'TX spenta' : `TX spenta, ${r.minutes} min`) : 'TX accesa';
    return `${r.call}: ${res}. ${stato}, potenza ${r.power} dBm, contatore ${r.counter}.`;
  };
  Sysop.nextSession = counter => { const s = counter & 0xFFFF; return s === 0 ? 1 : s; };   // come sendSysop della v2: la sessione e' il contatore a 16 bit, mai 0

  root.Sysop = Sysop;
  if (typeof module !== 'undefined' && module.exports) module.exports = Sysop;
})(typeof window !== 'undefined' ? window : globalThis);
