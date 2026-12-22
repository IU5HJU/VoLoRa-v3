// Lettura di un JPEG PROGRESSIVO fatto dall'app (jpeg_prog.js): larghezza, altezza e FINE DEI LIVELLI, per poterlo rimandare tale e quale (inoltro di un'immagine ricevuta). I livelli sono separati da un
// segmento COM di riempimento che porta l'offset a un multiplo di 16 (vedi jpeg_prog.js): la fine del livello 1 e del 2 e' la fine di quei due segmenti COM dopo la prima scansione; l'ultima e' la lunghezza.
//   JpegInfo.read(Uint8Array) -> { w, h, ends: [fine liv. 1, fine liv. 2, lunghezza] }  (ends = [lunghezza] se i livelli non si riconoscono)
(function (root) {
  'use strict';
  function read(d) {
    if (!d || d.length < 4 || d[0] !== 0xFF || d[1] !== 0xD8) throw new Error('non e\' un JPEG');
    var w = 0, h = 0, i = 2, vistoSos = false, coms = [];
    while (i + 4 <= d.length) {
      if (d[i] !== 0xFF) { i++; continue; }
      var m = d[i + 1];
      if (m === 0xFF) { i++; continue; }
      if (m === 0xD9) break;
      if (m === 0x00 || (m >= 0xD0 && m <= 0xD7) || m === 0x01) { i += 2; continue; }
      var len = (d[i + 2] << 8) | d[i + 3];
      if (m === 0xC0 || m === 0xC1 || m === 0xC2) { h = (d[i + 5] << 8) | d[i + 6]; w = (d[i + 7] << 8) | d[i + 8]; }
      if (m === 0xFE && vistoSos) coms.push(i + 2 + len);
      if (m === 0xDA) {
        vistoSos = true; i += 2 + len;
        while (i + 1 < d.length && !(d[i] === 0xFF && d[i + 1] !== 0x00 && !(d[i + 1] >= 0xD0 && d[i + 1] <= 0xD7))) i++;      // dati entropici fino al marcatore successivo
        continue;
      }
      i += 2 + len;
    }
    var ends = coms.length === 2 ? [coms[0], coms[1], d.length] : [d.length];
    return { w: w, h: h, ends: ends };
  }
  root.JpegInfo = { read: read };
})(typeof window !== 'undefined' ? window : this);
