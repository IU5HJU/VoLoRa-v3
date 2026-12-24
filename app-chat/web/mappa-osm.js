// Tessere OpenStreetMap per la mappa dell'app (25/12/2026). UNICO file di web/ con un indirizzo di rete: la regola «l'app funziona senza Internet» (CLAUDE.md) resta valida
// perche' le tessere sono un DI PIU' e partono SOLO se l'utente sceglie la modalita' «Mappa» (la modalita' «Quadrati» non fa nessuna richiesta, e' quella di partenza).
// Senza rete lo sfondo resta vuoto e la mappa lo dice. Licenza e attribuzione: © OpenStreetMap contributors (osm.org/copyright). Uso leggero: solo le tessere dell'area vista.
(function (root) {
  'use strict';
  root.VLOSM = { url: function (z, x, y) { return 'https://tile.openstreetmap.org/' + z + '/' + x + '/' + y + '.png'; }, attribution: '\u00a9 OpenStreetMap' };
})(typeof window !== 'undefined' ? window : this);
