// Verifica audio della scheda (08/12/2026): fondo del microfono, prova del microfono, toni con e senza radio, Codec2. Ripresa dalla pagina di configurazione della v2, con gli stessi giudizi.
// Serve a due pagine: telefono.html (comandi via Bluetooth) e scheda.html (comandi via USB, Web Serial). Ogni pagina passa i suoi canali:
//   AudioCheck.create({ cmd(testo, timeoutMs) -> Promise<string>, out(html, classe), setFloor(dBFS) -> Promise, fast() -> bool, buttons: [elementi da spegnere durante la prova] })
// e riceve { run, floor, mic, tones, codec }. I comandi sono MICMIS, TONI [RF] e PROVACODEC (firmware/v3/src/audio_tests.h).
(function (root) {
  'use strict';
  function create(io) {
    const AUD = { busy: false };
    const aOut = (html, cls) => io.out(html, cls);
    const boardCmd = (t, ms) => io.cmd(t, ms);
    function aKv(txt) { const m = {}; for (const x of txt.trim().split(/\s+/)) { const i = x.indexOf('='); if (i > 0) m[x.slice(0, i)] = x.slice(i + 1); } return m; }
    async function aCountdown(render) { const step = io.fast && io.fast() ? 20 : 1000; for (let n = 3; n >= 1; n--) { render(n); await new Promise(r => setTimeout(r, step)); } }
    async function aMicLevels() {                           // MICMIS: 3 s di misura; ritorna {fondo, min, max, frames}
      const r = await boardCmd('MICMIS', 12000);
      const line = r.split('\n').find(l => l.startsWith('CFG MIC '));
      if (!line) throw new Error(r.trim().split('\n')[0] || 'nessuna risposta dalla scheda');
      const m = aKv(line.slice(8)); for (const k of ['fondo', 'min', 'max', 'frames']) m[k] = Number(m[k]);
      if (line.includes('ERR') || !Number.isFinite(m.fondo) || !(m.frames >= 50)) throw new Error('nessun dato dal microfono');
      return m;
    }
    async function aRun(fn) {
      if (AUD.busy) return; AUD.busy = true;
      const ids = io.buttons || []; ids.forEach(e => { e.disabled = true; });
      try { await fn(); } catch (e) { aOut('Errore: ' + (e && e.message || e), 'err'); } finally { AUD.busy = false; ids.forEach(e => { e.disabled = false; }); }
    }
    async function aFloor() {
      await aCountdown(n => aOut('Resta in silenzio e non toccare il microfono: la misura parte tra ' + n + '…'));
      aOut('Misura in corso, resta in silenzio… (3 s)');
      const m = await aMicLevels();
      if (m.max <= -100) aOut('MISURA NON SALVATA. Il microfono non dà nessun segnale (' + m.max + ' dBFS è silenzio digitale assoluto): controlla VDD a 3,3 V, GND, L/R a GND e i pin SD, SCK, WS.', 'err');
      else if (m.max - m.min > 12) aOut('MISURA NON SALVATA. Durante i 3 secondi il livello è cambiato troppo (da ' + m.min + ' a ' + m.max + ' dBFS): rumore, voce o un tocco sul microfono. Ripeti in silenzio.', 'err');
      else if (m.fondo > -36) aOut('MISURA NON SALVATA. Il fondo misurato (' + m.fondo + ' dBFS) è troppo alto: il massimo ammesso è -36. Allontanati da rumori e ventole e ripeti.', 'err');
      else { const v = Math.max(-80, Math.min(-36, m.fondo)); await io.setFloor(v); aOut('Fondo misurato: ' + m.fondo + ' dBFS (da ' + m.min + ' a ' + m.max + ')' + (v !== m.fondo ? '. Il minimo ammesso è -80: salvato -80.' : ' e salvato (VMIC ' + v + ').'), 'ok'); }
    }
    async function aMic() {
      await aCountdown(n => aOut('Resta in silenzio: la prova parte tra ' + n + '…'));
      aOut('Resta in silenzio e non toccare il microfono… (3 s)');
      const sil = await aMicLevels();
      aOut('Ora parla vicino al microfono, per esempio <em>prova, uno, due, tre</em> (3 s)');
      const voc = await aMicLevels();
      const diff = voc.fondo - sil.fondo, lv = 'Silenzio ' + sil.fondo + ' dBFS, voce ' + voc.fondo + ' dBFS (differenza ' + (diff >= 0 ? '+' : '') + diff + ' dB).';
      if (sil.max <= -100 && voc.max <= -100) aOut('Il microfono non dà nessun segnale (silenzio digitale assoluto): non è collegato, o mancano VDD a 3,3 V, massa o i pin SD, SCK e WS. ' + lv, 'err');
      else if (sil.max - sil.min > 12) aOut('Il silenzio non era stabile (da ' + sil.min + ' a ' + sil.max + ' dBFS): hai parlato o toccato il microfono? Ripeti. ' + lv, 'err');
      else if (diff >= 15) aOut('Il microfono sente: la voce sta ' + diff + ' dB sopra il silenzio. ' + lv, 'ok');
      else if (diff >= 6) aOut('Differenza piccola (' + diff + ' dB): avvicina il microfono, parla più forte o controlla i collegamenti. ' + lv, 'err');
      else aOut('Il microfono non distingue la voce dal silenzio. Controlla VDD a 3,3 V, GND, L/R a GND, SCK/WS/SD. ' + lv, 'err');
    }
    async function aTones() {
      aOut('Ascolta i toni… Fase 1: senza radio. Fase 2: gli stessi toni mentre la scheda trasmette (antenna collegata). Circa 10 secondi.');
      const r = await boardCmd('TONI RF', 30000);
      const lines = r.split('\n'), f1 = [], f2 = [], meas = {}; let skip = null, pkts = null;
      for (const l of lines) {
        if (l.startsWith('CFG AUDIO rf f=')) f2.push(aKv(l.slice(13)));
        else if (l.startsWith('CFG AUDIO f=')) f1.push(aKv(l.slice(10)));
        else if (/^CFG AUDIO m[12] /.test(l)) meas[l[11]] = aKv(l.slice(13));
        else if (l.startsWith('CFG AUDIO rf skip=')) skip = l.slice(18).trim();
        else if (l.startsWith('CFG AUDIO rf pkts=')) pkts = l.slice(18).trim();
      }
      if (f1.length < 3) throw new Error(r.trim().split('\n')[0] || 'risposta incompleta dalla scheda');
      const row = m => { const base = Number(m.base), tone = Number(m.tone), d = tone - base; return { f: Number(m.f), base, tone, d, v: d >= 10 ? 'sentito' : d >= 3 ? 'dubbio' : 'non sentito' }; };
      const a = f1.map(row), b = f2.map(row), heard = a.filter(x => x.v === 'sentito').length, sg = d => (d >= 0 ? '+' : '') + d.toFixed(1);
      let txt = a.map((x, i) => x.f + ' Hz: ' + sg(x.d) + ' dB, ' + x.v + (b[i] ? ' · con radio ' + sg(b[i].d) + ' dB, ' + b[i].v : '')).join('<br>') + '<br>', cls = 'ok';
      if (heard >= 2) txt += 'Fase 1: il microfono ha sentito i toni: microfono, I2S, amplificatore e altoparlante sembrano vivi (se non li hai sentiti a orecchio, controlla che il microfono non li prenda dai fili: ripeti con l&rsquo;altoparlante scollegato).';
      else if (heard === 0 && a.every(x => x.d < 3)) { txt += 'Fase 1: il microfono non ha sentito i toni. Se li hai sentiti a orecchio l&rsquo;altoparlante funziona e il microfono è lontano o coperto; altrimenti controlla l&rsquo;amplificatore.'; cls = 'err'; }
      else { txt += 'Fase 1: risultato dubbio: ripeti avvicinando il microfono all&rsquo;altoparlante.'; cls = 'err'; }
      if (skip === 'nominativo') txt += '<br><strong>Fase 2 non eseguita:</strong> serve il nominativo e l&rsquo;antenna, perché la scheda trasmette.';
      else if (b.length >= 3 && meas['1'] && meas['2']) {
        const n = (m, k) => Number(m[k]);
        const ingress = Math.max(...a.map((x, i) => b[i].base - x.base)), dLevel = Math.max(ingress, n(meas['2'], 'rms') - n(meas['1'], 'rms'), n(meas['2'], 'agc') - n(meas['1'], 'agc')), dDc = n(meas['2'], 'dc') - n(meas['1'], 'dc');
        if (dLevel >= 10 || dDc >= 10) { txt += '<br><strong>Fase 2: la radiofrequenza rientra nel microfono</strong> (sale di ' + Math.max(dLevel, 0).toFixed(0) + ' dB): accorcia i fili del microfono, allontanali dall&rsquo;antenna, intrecciali o schermali; prova una potenza più bassa.'; cls = 'err'; }
        else if (dLevel >= 5 || dDc >= 5) { txt += '<br><strong>Fase 2: rientro di RF dubbio</strong> (+' + Math.max(dLevel, 0).toFixed(0) + ' dB): ripeti la prova in silenzio.'; cls = 'err'; }
        else txt += '<br><strong>Fase 2: nessun rientro di RF nel microfono.</strong>' + (pkts ? ' (' + pkts + ' pacchetti di prova)' : '');
      }
      aOut(txt, cls);
    }
    async function aCodec() {
      aOut('Parla per 3 secondi dopo il bip, poi ascolta due volte la stessa registrazione: la prima senza Codec2, la seconda con. Circa 12 secondi.');
      const r = await boardCmd('PROVACODEC', 30000);
      const line = r.split('\n').find(l => l.startsWith('CFG CODEC '));
      if (!line || line.startsWith('CFG CODEC ERR')) throw new Error((line || r.trim().split('\n')[0] || 'nessuna risposta').replace(/^CFG CODEC ERR\s*/, ''));
      const m = aKv(line.slice(10)), raw = Number(m.raw), dec = Number(m.dec), enc = Number(m.encms), dc = Number(m.decms), fr = Number(m.frames);
      const mem = r.split('\n').filter(l => l.startsWith('[codec] memoria'));
      let txt = 'Livello: microfono ' + raw.toFixed(1) + ' dBFS (picco ' + m.rawpeak + '), dopo Codec2 ' + dec.toFixed(1) + ' dBFS (picco ' + m.decpeak + '). Tempi per frame da 40 ms: codifica ' + (enc / fr).toFixed(1) + ' ms, decodifica ' + (dc / fr).toFixed(1) + ' ms.', cls = 'ok';
      if (raw < -50) { txt += ' Il microfono ha dato poco segnale: hai parlato dopo il bip?'; cls = 'err'; }
      else if (Math.abs(dec - raw) > 8) { txt += ' Il livello dopo Codec2 differisce molto: ascolta e confronta.'; cls = 'err'; }
      if (enc / fr > 30 || dc / fr > 30) { txt += ' Attenzione: un frame richiede più di 30 ms su 40: la voce in tempo reale è al limite.'; cls = 'err'; }
      txt += ' Ascolto 1 chiaro e 2 robotico ma comprensibile: tutto normale. Ascolto 1 chiaro e 2 solo crepitii: il difetto è nel Codec2 sulla scheda.';
      aOut(txt + (mem.length ? '<br>' + mem.join('<br>') : ''), cls);
    }

    return { run: aRun, floor: aFloor, mic: aMic, tones: aTones, codec: aCodec };
  }
  root.AudioCheck = { create };
})(typeof window !== 'undefined' ? window : globalThis);
