// MAPPA «INTERNET» = copia della mappa del reflector (25/12/2026). SECONDO file di web/ con un indirizzo di rete (l'altro e' mappa-osm.js): la regola «l'app funziona senza Internet» (CLAUDE.md)
// resta valida perche' i dati del reflector sono un DI PIU' e si leggono SOLO se l'utente sceglie la mappa «Internet» e c'e' rete; senza, la mappa lo dice. La lettura di /status.json la fa la
// parte Android dell'app (la porta pubblica del reflector non manda i permessi CORS e puo' essere http): da qui solo l'indirizzo di partenza, modificabile nelle impostazioni dell'app.
(function (root) {
  'use strict';
  var BASE = 'https://volora.iu5hju.it';
  root.VLREFL = {
    base: BASE,
    // dall'indirizzo scritto dall'utente (con o senza «/mappa», con o senza barra finale) all'indirizzo del file di stato pubblico
    statusUrl: function (b) { var s = String(b || BASE).trim().replace(/\/+$/, '').replace(/\/mappa$/i, ''); if (!/^https?:\/\//i.test(s)) s = 'https://' + s; return s + '/status.json'; }
  };
})(typeof window !== 'undefined' ? window : this);
