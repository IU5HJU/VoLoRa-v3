// GENERATO da tools/gen_nodo_page.py da firmware/v3/web/nodo.html: non modificare a mano.
// La pagina di configurazione del nodo sulla rete di casa (nodo_web.h, main_nodo.cpp).
#pragma once

static const char kNodoPage[] = R"HTML(<!doctype html>
<html lang="it"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>VoLoRa V3: il nodo</title>
<style>
body{font-family:system-ui,sans-serif;max-width:34rem;margin:0 auto;padding:1rem;background:#fff;color:#14181f}
@media(prefers-color-scheme:dark){body{background:#12161b;color:#e6eaee}input{background:#1a2028;color:#e6eaee;border-color:#2d3641}}
label{display:block;margin-top:.8rem;font-weight:600}
select{font:inherit;padding:.5rem;width:100%;box-sizing:border-box;margin-top:.2rem;border:1px solid #9aa5b1;border-radius:.3rem}
input{font:inherit;padding:.5rem;width:100%;box-sizing:border-box;margin-top:.2rem;border:1px solid #9aa5b1;border-radius:.3rem}
input[type=checkbox]{width:auto;margin-right:.5rem}
button{font:inherit;padding:.6rem;width:100%;margin-top:1rem;background:#0b5ed7;color:#fff;border:0;border-radius:.4rem}
button:disabled{background:#8a94a3}
h1{font-size:1.4rem}h2{font-size:1.1rem;margin:1.5rem 0 0;padding-top:.6rem;border-top:2px solid #cfd4db}
.hint{color:#667;font-size:.85rem;margin:.2rem 0 0}
#st{margin-top:1rem;padding:.6rem;border-radius:.4rem}
#st.ok{background:#d9f2e0;color:#14532d}#st.err{background:#fde2e2;color:#7f1d1d}#st.wait{background:#e6eaee;color:#14181f}
#stato{padding:.6rem;border-radius:.4rem;background:#eef2f7;color:#14181f}
h3{font-size:1rem;margin:1rem 0 0}
button.sec{background:#5b6573}
button.locked{background:#b26a00;color:#fff;opacity:.85;cursor:not-allowed}
</style></head><body>
<h1>VoLoRa V3: il nodo</h1>
<p id="stato">Leggo le impostazioni…</p>
<form id="f" autocomplete="off">
<label for="call">Nominativo del nodo (il /N si aggiunge da solo)</label><input id="call" maxlength="12" spellcheck="false" placeholder="N0CALL">
<label for="loc">Posizione del nodo (sempre trasmessa): locatore di 6 caratteri, oppure latitudine e longitudine in gradi decimali</label><input id="loc" maxlength="40" spellcheck="false" autocomplete="off" placeholder="JN53kt  oppure  43.7693, 11.2559">
<p class="hint" style="margin:.2rem 0 0">Il locatore da' il centro di un quadrato di circa 7 x 4,6 km: la posizione vera puo' stare a 2-4 km. Con le coordinate (per esempio da una mappa o dal GPS) distanze e coperture sono precise.</p>
<h2>Radio</h2>
<label for="freq">Frequenza di lavoro (MHz)</label><input id="freq" inputmode="decimal" maxlength="10" spellcheck="false" placeholder="433.475">
<p class="hint">Impostala uguale su tutte le schede della rete. Si controlla solo il campo di sintonia del chip.</p>
<label for="pow">Potenza (dBm)</label><select id="pow"></select>
<h2>Wi-Fi</h2>
<label for="wssid">Nome della rete (senza spazi)</label><input id="wssid" maxlength="39" spellcheck="false">
<label for="wpass">Password (vuota = lascia quella salvata)</label><input id="wpass" type="text" maxlength="69" autocomplete="off" data-lpignore="true" data-1p-ignore spellcheck="false">
<h2>Reflector</h2>
<label for="rhost">Indirizzo del reflector</label><input id="rhost" maxlength="47" spellcheck="false" placeholder="reflector.example.org">
<label for="rport">Porta</label><input id="rport" type="number" min="1" max="65535" value="5400">
<label for="rid">Id del nodo (scelto nel file dei client del reflector)</label><input id="rid" type="number" min="1">
<label for="rkey">Chiave (32 cifre esadecimali; vuota = lascia quella salvata)</label><input id="rkey" type="text" maxlength="32" autocomplete="off" data-lpignore="true" data-1p-ignore spellcheck="false">
<h2>Chiave del sysop</h2>
<label for="skey">Chiave del sysop del nodo (32 cifre esadecimali; vuota = lascia quella salvata)</label><input id="skey" maxlength="32" autocomplete="off" spellcheck="false">
<p class="hint">Firma i comandi del sysop e i <strong>firmware dell'aggiornamento</strong>: senza chiave il nodo non accetta nessun aggiornamento. Una chiave per nodo; non si rilegge mai dal nodo.</p>
<h2>Il nodo su APRS e identificazione</h2>
<label for="ntext">Testo del nodo su APRS (facoltativo, fino a 40 caratteri)</label><input id="ntext" maxlength="40" spellcheck="false" placeholder="Nodo VoLoRa V3">
<p class="hint">Lo legge chi guarda la mappa APRS. Vuoto = il testo di base.</p>
<label for="idint">Identificazione ogni (minuti, 1-10)</label><input id="idint" type="number" min="1" max="10" value="10">
<p class="hint">Ogni quanti minuti di attività il ripetitore dice il suo nominativo. Si applica al riavvio.</p>
<button type="button" id="idnow">Trasmetti l'identificativo adesso</button>
<p class="hint" id="idnowmsg">Per provare il nodo: dice il nominativo con il <code>/N</code> e la frequenza, solo se il canale è libero. Non cambia nessuna impostazione.</p>
<h2>Riposo e sveglia</h2>
<label><input id="riposo" type="checkbox" checked>Nodo a riposo a R10: la voce lo sveglia</label>
<p class="hint">A riposo il nodo ascolta a R10 (incontro e dati). La mobile in <strong>voce standard</strong> lo sveglia con un HELLO R10 al primo PTT dopo un silenzio; il nodo passa a R5 e ripete la voce. Spenta, il nodo sta sempre in voce a R5 (come prima). Vale dal riavvio; serve il nominativo del nodo (con il nominativo il nodo ascolta la voce standard V3, anche con la spunta «Ripetitore isofrequenza» spenta).</p>
<label for="tenuta">Tenuta: secondi di veglia dopo l'ultimo pacchetto di voce (10-120)</label><input id="tenuta" type="number" min="10" max="120" value="40">
<p class="hint">Scaduta la tenuta il nodo manda un BEACON a R5 («torno a R10: al prossimo PTT serve la sveglia») e torna a R10.</p>
<h2>L'ora per le mobili</h2>
<label><input id="ora10" type="checkbox" checked>BEACON con l'ora anche a R10 (per le mobili in voce diretta a riposo)</label>
<p class="hint">Il nodo prende l'ora da NTP e la manda alle mobili con un BEACON ogni 10 minuti a R5 (voce standard). Con questa spunta ne manda anche uno a <strong>R10</strong>, per le mobili ferme in voce diretta che ascoltano a R10. Il beacon a R10 esce in una <strong>finestra riservata ai nodi</strong> (gli ultimi 2 s del ciclo da 10 s, che le mobili non usano), scelta dal nominativo: una mobile con lo stesso nominativo base non si sovrappone mai. A R10 il frame dura circa 1,3 s e in quel tempo il nodo non sente la voce a R5. Serve il Wi-Fi (NTP).</p>
<label for="ora10n">Salta il beacon a R10 se nel periodo ci sono almeno questi turni di voce (0 = non saltare mai)</label><input id="ora10n" type="number" min="0" max="50" value="3">
<p class="hint"><strong>Regola automatica.</strong> Un nodo in altura con molto traffico ha già le mobili sincronizzate dal beacon a R5, che sentono di continuo, e il beacon a R10 toglie alla voce circa 1,3 s di sordità. Se nei 10 minuti precedenti il nodo ha sentito o trasmesso almeno questo numero di turni di voce (di base 3), il beacon a R10 di quel periodo <strong>si salta</strong>. Con poco traffico (un nodo di casa) esce sempre. Vale solo con la spunta qui sopra accesa: la spunta è l'interruttore generale.</p>
<h2>Ripetitore</h2>
<label><input id="rep" type="checkbox">Ripetitore isofrequenza (in più): il nodo ripete in aria la voce che sente in aria</label>
<strong>Che cosa fa il ripetitore</strong>
<ul class="hint" style="margin:.3em 0 0 1.2em;padding:0">
<li><strong>Anche con la spunta spenta</strong> il nodo ascolta sempre la voce V3, la manda in Internet (reflector) e trasmette in radio quello che arriva da Internet. La spunta aggiunge solo la ripetizione radio → radio.</li>
<li>Il nodo è un <strong>ripetitore isofrequenza</strong>: riceve e ritrasmette sulla <strong>stessa frequenza</strong>. Non usa due frequenze come i ripetitori FM.</li>
<li>Lavora a <strong>turni molto veloci</strong>: prima ascolta (RX), poi trasmette (TX), poi torna ad ascoltare. Non fa le due cose insieme.</li>
<li>Una scheda mobile parla in <strong>Voce standard</strong> vicino al nodo. Il nodo ripete la sua voce subito dopo, con un ritardo di una frazione di secondo.</li>
<li>Così la sentono anche le mobili che non la sentirebbero direttamente: <strong>più portata</strong>, come con un ripetitore su un colle.</li>
<li>Con il <strong>reflector</strong> collegato, il nodo porta la stessa voce anche in rete.</li>
<li>Ogni tanto il nodo dice il suo nominativo, con il <code>/N</code> in fondo.</li>
<li>Due nodi che si sentono fra loro vanno messi su <strong>frequenze diverse</strong>.</li>
<li>Per accenderlo servono il nominativo e la posizione del nodo (locatore o coordinate).</li>
</ul>
<label for="nssid">SSID APRS (1-15) con cui il reflector pubblica il nodo</label><input id="nssid" type="number" min="1" max="15" value="11">
<button type="submit" id="save">Salva e riavvia il nodo</button>
<p class="hint">Si salva tutto insieme e il nodo si riavvia una sola volta (se qualcosa è cambiato). Le impostazioni restano nella scheda anche dopo un aggiornamento del firmware.</p>
</form>
<h2>Archivio delle foto e dei file</h2>
<p class="hint">Le foto arrivate dalla radio e i file caricati stanno su una pagina a parte, che non legge niente dalla SD finché non lo chiedi: <a href="/archivio">apri l'archivio</a>.</p>
<h2>Aggiornamento del firmware</h2>
<div id="ota">
<p class="hint" id="otast">Leggo lo stato…</p>
<label for="otaurl">Indirizzo del firmware (la cartella dove stanno <code>build.json</code> e <code>nodo.vl3f</code>)</label><input id="otaurl" type="text" maxlength="150" autocomplete="off" spellcheck="false">
<p class="hint">Di base è la pagina del progetto su GitHub. L'aggiornamento si fa <strong>solo da Wi-Fi</strong>. Il nodo controlla scheda, ruolo, versione più nuova, lunghezza, CRC e SHA-256, e che lo SHA-256 sia quello di <code>build.json</code>. Il certificato HTTPS non viene verificato.</p>
<button type="button" class="sec" id="otasave">Salva l'indirizzo</button> <button type="button" id="otasearch">Cerca aggiornamento</button> <button type="button" id="otago">Scarica e installa</button> <button type="button" id="otaclear">Annulla</button>
<div style="height:8px;background:#ccc;margin:.6em 0"><div id="otabar" style="height:8px;width:0;background:#2a7"></div></div>
<p id="otamsg" class="hint"></p>
<p class="hint">Il firmware nuovo parte <strong>in prova</strong>: se non si conferma (radio viva e 3 minuti di funzionamento sano) il nodo <strong>torna da solo alla versione di prima</strong>. Il nodo non installa con una voce in corso. Aggiorna <strong>un nodo per volta</strong>, per non lasciare la rete senza ripetitori.</p>
</div>
<p id="st" hidden></p>
<script>
'use strict';
const $ = id => document.getElementById(id);
const say = (t, c) => { const e = $('st'); e.hidden = !t; e.textContent = t; e.className = c || ''; };
let first = true, cur = null;
async function load() {
  const r = await fetch('/api/cfg', { cache: 'no-store' }); if (!r.ok) throw new Error('HTTP ' + r.status);
  const c = cur = await r.json();
  const set = (id, v) => { if (first || document.activeElement !== $(id)) $(id).value = v; };
  set('freq', c.freq ? Number(c.freq).toFixed(3) : '');
  const sel = $('pow'), POT = [17, 14, 10, 7, 5, 2, 0, -3, -6, -9].filter(v => v >= c.pmin && v <= c.pmax);
  if (sel.options.length !== POT.length) { sel.innerHTML = ''; for (const v of POT) { const o = document.createElement('option'); o.value = v; o.textContent = v + ' dBm'; sel.appendChild(o); } }
  if (first || document.activeElement !== sel) sel.value = String(c.power);
  set('ntext', c.ntext || ''); set('idint', c.idint || 10);
  set('call', (c.call || '').replace(/\/N$/i, '')); set('loc', c.loc || ''); set('wssid', c.wssid || ''); set('rhost', c.rhost || 'iu5hju.ddns.net'); set('rport', c.rport || 5400); set('rid', c.rid || ''); set('nssid', c.nssid || 11);
  if (first || document.activeElement !== $('rep')) $('rep').checked = !!c.rep;
  if (first || document.activeElement !== $('ora10')) $('ora10').checked = c.ora10 !== false;
  set('ora10n', c.ora10n === undefined ? 3 : c.ora10n);
  if (first || document.activeElement !== $('riposo')) $('riposo').checked = c.riposo !== false;
  set('tenuta', c.tenuta === undefined ? 40 : c.tenuta);
  $('wpass').placeholder = c.wpass ? 'salvata' : ''; $('rkey').placeholder = c.rkey ? 'salvata' : ''; $('skey').placeholder = c.skey ? 'salvata' : '';
  $('stato').textContent = 'Nodo ' + c.chip + ', firmware ' + c.fw + ' · ' + (c.call ? 'nominativo ' + c.call : 'NOMINATIVO NON IMPOSTATO (la radio non ascolta)') + ' · Wi-Fi ' + (c.wifi ? 'collegato (' + c.ip + ')' : 'non collegato') +
    ' · reflector ' + (c.rhost ? (c.link ? 'collegamento ATTIVO' + (c.v3 ? ' (V3)' : '') : 'collegamento giù') : 'non configurato') + ' · ripetitore ' + (c.rep ? 'acceso' : 'spento');
  first = false;
}
$('f').addEventListener('submit', async ev => {
  ev.preventDefault(); $('save').disabled = true; say('Salvo…', 'wait');
  const b = new URLSearchParams();
  for (const id of ['skey', 'ora10n', 'tenuta', 'ntext', 'idint', 'freq', 'pow', 'call', 'loc', 'wssid', 'wpass', 'rhost', 'rport', 'rid', 'rkey', 'nssid']) b.set(id, $(id).value);
  b.set('rep', $('rep').checked ? '1' : '0'); b.set('ora10', $('ora10').checked ? '1' : '0'); b.set('riposo', $('riposo').checked ? '1' : '0');
  try {
    const r = await fetch('/api/salva', { method: 'POST', body: b });
    const j = await r.json();
    if (!j.ok) { say(j.msg || 'Non riuscito.', 'err'); $('save').disabled = false; return; }
    if (!j.riavvio) { say(j.msg, 'ok'); $('save').disabled = false; await load(); return; }
    say('Salvato. Il nodo si riavvia…', 'wait'); $('wpass').value = ''; $('rkey').value = ''; $('skey').value = '';
    const t0 = Date.now(); await new Promise(r => setTimeout(r, 4000));
    for (;;) {
      try { await load(); say('Fatto: il nodo è ripartito con le nuove impostazioni.', 'ok'); break; } catch (e) { if (Date.now() - t0 > 90000) { say('Il nodo non risponde: aspetta un po’ e ricarica la pagina (se cambia rete Wi-Fi può avere un altro indirizzo).', 'err'); break; } await new Promise(r => setTimeout(r, 2000)); }
    }
  } catch (e) { say('Il nodo non risponde: ' + e.message, 'err'); }
  $('save').disabled = false;
});
$('idnow').addEventListener('click', async () => {
  $('idnow').disabled = true;
  try { const r = await fetch('/api/identifica', { method: 'POST' }); const j = await r.json(); $('idnowmsg').textContent = j.msg || (j.ok ? 'Fatto.' : 'Non riuscito.'); $('idnowmsg').className = j.ok ? 'hint ok' : 'hint err'; }
  catch (e) { $('idnowmsg').textContent = 'Il nodo non risponde: ' + e.message; $('idnowmsg').className = 'hint err'; }
  $('idnow').disabled = false;
});
// ---- aggiornamento del firmware da indirizzo (docs/ota-nodo-v3.md §9): cerca, scarica e installa; il lavoro lo fa il nodo, la pagina guarda lo stato
async function otaStatus() { const r = await fetch('/api/ota'); return r.json(); }
let otaUrlSet = false;
function otaShow(s) {
  let t = 'Versione in funzione: ' + s.build + ' (' + s.tag + '). SD: ' + (s.sd ? 'si' : 'NO') + ', area OTA ' + (s.area ? 'pronta' : 'NON pronta') + '.';
  if (s.disponibile) t += ' Disponibile: ' + s.disponibile + (s.disponibile > s.build ? ' (più nuova)' : ' (già installata o più vecchia)') + '.';
  if (s.prova === 1) t += ' Firmware nuovo IN PROVA (versione ' + s.nuova + ', avvio ' + s.avvii + ' di 3): si conferma da solo dopo 3 minuti sani. «Cerca» e «Scarica» sono bloccati (arancioni) finché non si conferma.';
  if (s.prova === 2) t += ' Tornato alla versione di prima: la ' + s.cattiva + ' non si è confermata (una versione tornata indietro non si reinstalla da sola: serve una compilazione più nuova).';
  if (s.causa && s.prova) t += ' Causa degli avvii in prova: ' + s.causa;
  $('otast').textContent = t;
  if (!otaUrlSet && s.url) { $('otaurl').value = s.url; otaUrlSet = true; }
  const busy = s.cerco || s.scarico || s.applico;
  const trial = s.prova === 1;                     // firmware in prova: un riavvio prima della conferma lo farebbe tornare indietro, quindi Cerca e Scarica restano bloccati (e di un altro colore)
  $('otasearch').disabled = busy || trial; $('otago').disabled = busy || trial; $('otasave').disabled = busy;
  $('otasearch').classList.toggle('locked', trial); $('otago').classList.toggle('locked', trial);
  $('otasearch').title = $('otago').title = trial ? 'Bloccato: il firmware nuovo e\' in prova, aspetta la conferma' : '';
  $('otabar').style.width = (s.scarico && s.pezzi ? Math.round(100 * s.ricevuti / s.pezzi) : 0) + '%';
  return s;
}
const otaSay = (t, cls) => { $('otamsg').textContent = t; $('otamsg').className = 'hint ' + (cls || ''); };
const otaPost = async (path, body) => (await fetch(path, { method: 'POST', headers: body ? { 'Content-Type': 'application/x-www-form-urlencoded' } : {}, body })).json();
async function otaWait(flag, text) {
  for (let i = 0; i < 1200; i++) {
    await new Promise(r => setTimeout(r, 700));
    const s = otaShow(await otaStatus());
    if (!s[flag]) return s;
    otaSay(text(s));
  }
  throw new Error('il nodo non finisce');
}
$('otasave').addEventListener('click', async () => {
  try { const j = await otaPost('/api/ota/indirizzo', 'url=' + encodeURIComponent($('otaurl').value.trim())); otaSay(j.msg, j.ok ? 'ok' : 'err'); otaShow(await otaStatus()); otaUrlSet = false; if (j.ok) otaShow(await otaStatus()); }
  catch (e) { otaSay('Il nodo non risponde: ' + e.message, 'err'); }
});
$('otasearch').addEventListener('click', async () => {
  try {
    const sv = await otaPost('/api/ota/indirizzo', 'url=' + encodeURIComponent($('otaurl').value.trim()));
    if (!sv.ok) { otaSay(sv.msg, 'err'); return; }
    const j = await otaPost('/api/ota/cerca'); if (!j.ok) { otaSay(j.msg, 'err'); return; }
    otaSay(j.msg);
    const t0 = Date.now(); let gone = false;                  // il nodo si riavvia in modalità aggiornamento, cerca e torna normale
    for (;;) {
      await new Promise(r => setTimeout(r, 3000));
      try {
        const s = await otaStatus();
        if (gone) { otaShow(s); otaSay(s.msg || 'Il nodo è ripartito.', s.disponibile > s.build ? 'ok' : (s.disponibile ? '' : 'err')); break; }
        if (Date.now() - t0 > 20000) { otaSay('Il nodo non si è riavviato: ' + (s.msg || 'riprova.'), 'err'); break; }
      } catch (e) {
        if (!gone) { gone = true; otaSay('Il nodo cerca da solo: ci vuole circa un minuto. Guarda lo schermo del nodo.'); }
        if (Date.now() - t0 > 300000) { otaSay('Il nodo non risponde: aspetta e ricarica la pagina.', 'err'); break; }
      }
    }
  } catch (e) { otaSay('Il nodo non risponde: ' + e.message, 'err'); }
});
$('otago').addEventListener('click', async () => {
  if (!confirm('Scaricare e installare il firmware? Il nodo si riavvia in modalità aggiornamento (voce ferma, alcuni minuti), scarica da solo e si riavvia ancora. Se non si conferma torna da solo alla versione di prima. Non farlo con una voce in corso.')) return;
  try {
    const sv = await otaPost('/api/ota/indirizzo', 'url=' + encodeURIComponent($('otaurl').value.trim()));
    if (!sv.ok) { otaSay(sv.msg, 'err'); return; }
    const a = await otaPost('/api/ota/scarica'); if (!a.ok) { otaSay(a.msg, 'err'); return; }
    otaSay(a.msg);
    // il nodo si riavvia in modalità aggiornamento (senza Bluetooth, radio e pagina: serve la memoria per il collegamento sicuro): la pagina aspetta che sparisca e torni
    const t0 = Date.now(); let gone = false;
    for (;;) {
      await new Promise(r => setTimeout(r, 3000));
      try {
        const s = await otaStatus();
        if (gone) { otaShow(s); otaSay((s.msg || 'Il nodo è ripartito.') + (s.prova === 1 ? ' Firmware ' + s.nuova + ' in prova.' : ''), /non riuscit|Non installato/i.test(s.msg || '') ? 'err' : 'ok'); break; }
        if (Date.now() - t0 > 20000) { otaSay('Il nodo non si è riavviato: ' + (s.msg || 'riprova.'), 'err'); break; }
      } catch (e) {
        if (!gone) { gone = true; otaSay('Il nodo scarica e installa da solo: ci vogliono alcuni minuti. Guarda lo schermo del nodo.'); }
        if (Date.now() - t0 > 900000) { otaSay('Il nodo non risponde: aspetta e ricarica la pagina.', 'err'); break; }
      }
    }
  } catch (e) { otaSay('Il nodo non risponde: ' + e.message, 'err'); }
});
$('otaclear').addEventListener('click', async () => { const j = await otaPost('/api/ota/annulla'); otaSay(j.msg, j.ok ? 'ok' : 'err'); $('otabar').style.width = '0'; otaShow(await otaStatus()); });
otaStatus().then(otaShow).catch(() => {});
load().catch(e => { $('stato').textContent = 'Non riesco a leggere le impostazioni: ' + e.message; });
setInterval(() => { if (!$('save').disabled) load().catch(() => {}); }, 15000);
</script></body></html>)HTML";
