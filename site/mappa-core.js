// Mappa interattiva VoLoRa: nucleo della logica (senza DOM, provabile con Node).
// Studio: docs/mappa-interattiva.md. Prototipo fase 1: i dati arrivano da un simulatore (mappa-sim.js).
(function (root) {
  'use strict';

  // Una stazione: { id, kind: 'mobile'|'nodo'|'reflector', name, lat, lon, pos: 'GPS'|'QTH', internet?: bool }
  // Un rapporto (report) di trasmissione, come lo potrebbe produrre il collettore sul reflector:
  //   { id, t0, dur, mode: 'voce'|'testo'|'v3', src, hops: [id nodo...], internet: bool,
  //     tx_nodes: [id nodo...], dst: id|null, dst_node: id|null }
  // hops: nodi attraversati in radio dopo la sorgente, nell'ordine; l'ultimo e' il nodo che entra in rete (RX).
  // tx_nodes: nodi ai quali il reflector manda la voce da trasmettere in radio.
  // dst/dst_node: destinatario V3 e nodo dal quale gli arriva (solo oggetti V3 indirizzati).

  var REFLECTOR_ID = 'REFLECTOR';

  // Tratti della tratta: { from, to, medium: 'radio'|'internet' }
  function buildLinks(rep) {
    var links = [];
    var chain = [rep.src].concat(rep.hops || []);
    for (var i = 0; i + 1 < chain.length; i++) links.push({ from: chain[i], to: chain[i + 1], medium: 'radio' });
    var last = chain[chain.length - 1];
    if (rep.internet) {
      links.push({ from: last, to: REFLECTOR_ID, medium: 'internet' });
      (rep.tx_nodes || []).forEach(function (n) {
        if (n !== last) links.push({ from: REFLECTOR_ID, to: n, medium: 'internet' });
      });
      if (rep.dst && rep.dst_node) links.push({ from: rep.dst_node, to: rep.dst, medium: 'radio' });
    } else if (rep.dst && rep.dst !== last) {
      links.push({ from: last, to: rep.dst, medium: 'radio' });
    }
    return links;
  }

  // Ruoli per il colore: src = chi trasmette; hop = ripete in radio; rx = nodo che entra in rete (verde);
  // out = nodi a cui arriva la voce da trasmettere (rosso). Come la pagina pubblica del reflector (RX verde, TX rosso).
  function buildRoles(rep) {
    var roles = {};
    roles[rep.src] = 'tx';
    var hops = rep.hops || [];
    hops.forEach(function (h, i) { roles[h] = 'hop'; });
    if (rep.internet && hops.length) roles[hops[hops.length - 1]] = 'rx';
    if (rep.internet) {
      roles[REFLECTOR_ID] = 'net';
      (rep.tx_nodes || []).forEach(function (n) { if (!roles[n]) roles[n] = 'out'; });
    }
    return roles;
  }

  function usesInternet(rep) { return !!rep.internet; }

  // Locatore Maidenhead a 6 caratteri (la posizione e' sempre dichiarata: regole-radioamatoriali.md).
  function locator(lat, lon) {
    var A = 'ABCDEFGHIJKLMNOPQRSTUVWX', a = 'abcdefghijklmnopqrstuvwx';
    var lo = lon + 180, la = lat + 90;
    var f1 = Math.floor(lo / 20), f2 = Math.floor(la / 10);
    var s1 = Math.floor((lo % 20) / 2), s2 = Math.floor((la % 10) / 1);
    var u1 = Math.floor(((lo % 2) / 2) * 24), u2 = Math.floor(((la % 1) / 1) * 24);
    return A[f1] + A[f2] + s1 + s2 + a[u1] + a[u2];
  }

  // Distanza sulla sfera, km (come la distanza dal nodo mostrata dal reflector).
  function distKm(a, b) {
    var R = 6371, rad = Math.PI / 180;
    var dLa = (b.lat - a.lat) * rad, dLo = (b.lon - a.lon) * rad;
    var h = Math.sin(dLa / 2) * Math.sin(dLa / 2) +
      Math.cos(a.lat * rad) * Math.cos(b.lat * rad) * Math.sin(dLo / 2) * Math.sin(dLo / 2);
    return 2 * R * Math.asin(Math.sqrt(h));
  }


  // Locatore Maidenhead (4, 6 o 8 caratteri) -> centro del quadrato; null se non valido (come position.h).
  function fromLocator(loc) {
    loc = String(loc || '').toUpperCase();
    var n = loc.length;
    if (n !== 4 && n !== 6 && n !== 8) return null;
    var a = loc.charCodeAt(0) - 65, b = loc.charCodeAt(1) - 65;
    if (a < 0 || a > 17 || b < 0 || b > 17 || !/^[0-9]{2}$/.test(loc.substr(2, 2))) return null;
    var lon = a * 20 - 180 + Number(loc[2]) * 2, lat = b * 10 - 90 + Number(loc[3]), wLon = 2, wLat = 1;
    if (n >= 6) {
      var c = loc.charCodeAt(4) - 65, d = loc.charCodeAt(5) - 65;
      if (c < 0 || c > 23 || d < 0 || d > 23) return null;
      wLon = 2 / 24; wLat = 1 / 24; lon += c * wLon; lat += d * wLat;
    }
    if (n === 8) {
      if (!/^[0-9]{2}$/.test(loc.substr(6, 2))) return null;
      wLon /= 10; wLat /= 10; lon += Number(loc[6]) * wLon; lat += Number(loc[7]) * wLat;
    }
    return { lat: lat + wLat / 2, lon: lon + wLon / 2 };
  }

  // Blocco posizione di 7 byte (position.h): tipo 0 = locatore ASCII, tipo 1 = GPS a 24 bit. -> {lat, lon, pos:'GPS'|'QTH'} o null.
  function decodePos7(b) {
    if (!b || b.length < 7) return null;
    if (b[0] === 0) {
      var t = ''; for (var i = 1; i < 7; i++) if (b[i]) t += String.fromCharCode(b[i]);
      var r = fromLocator(t); return r ? { lat: r.lat, lon: r.lon, pos: 'QTH' } : null;
    }
    var la = (b[1] << 16) | (b[2] << 8) | b[3], lo = (b[4] << 16) | (b[5] << 8) | b[6];
    var lat = la / 16777216 * 180 - 90, lon = lo / 16777216 * 360 - 180;
    return (lat < -90 || lat > 90) ? null : { lat: lat, lon: lon, pos: 'GPS' };
  }


  // Rubrica della zona (pacchetto di zona, docs/mappa-interattiva.md §7): { formato: 'vl-rubrica-1', zona, nodi: [{ call, label?, lat, lon }] }.
  // Si controlla tutto: un file sbagliato non deve rompere la mappa. Ritorna { zona, nodi } con i soli elementi validi, o null.
  function parseRubrica(txt) {
    var j; try { j = typeof txt === 'string' ? JSON.parse(txt) : txt; } catch (e) { return null; }
    if (!j || j.formato !== 'vl-rubrica-1' || !Array.isArray(j.nodi)) return null;
    var nodi = [];
    j.nodi.forEach(function (n) {
      if (!n || typeof n.call !== 'string' || !/^[A-Za-z0-9\/-]{1,12}$/.test(n.call)) return;
      if (typeof n.lat !== 'number' || typeof n.lon !== 'number' || !(n.lat >= -90 && n.lat <= 90 && n.lon >= -180 && n.lon <= 180)) return;
      nodi.push({ call: n.call.toUpperCase(), label: typeof n.label === 'string' ? n.label.slice(0, 40) : '', lat: n.lat, lon: n.lon });
    });
    return { zona: typeof j.zona === 'string' ? j.zona.slice(0, 60) : '', nodi: nodi };
  }
  function lookupCall(rub, call) {
    if (!rub || !call) return null;
    var c = String(call).toUpperCase();
    for (var i = 0; i < rub.nodi.length; i++) if (rub.nodi[i].call === c) return rub.nodi[i];
    return null;
  }

  // Stato della mappa: stazioni e trasmissioni attive. Il disegno e' separato (mappa.html).
  function createState() {
    return { stations: {}, active: {}, log: [], selected: null };
  }

  function setStation(st, s) { st.stations[s.id] = s; }

  // Avvia una trasmissione: ritorna l'evento attivo con tratte e ruoli. Riferimenti a stazioni sconosciute si scartano.
  function startReport(st, rep) {
    var links = buildLinks(rep).filter(function (l) { return st.stations[l.from] && st.stations[l.to]; });
    links.forEach(function (l) { l.q = (rep.q && rep.q[l.from + '>' + l.to]) || null; });
    var ev = { rep: rep, links: links, roles: buildRoles(rep), internet: usesInternet(rep), ended: false };
    st.active[rep.id] = ev;
    st.log.unshift(ev);
    if (st.log.length > 300) st.log.length = 300;
    return ev;
  }

  function endReport(st, id) {
    var ev = st.active[id];
    if (!ev) return null;
    ev.ended = true;
    delete st.active[id];
    return ev;
  }

  // Ruolo corrente di una stazione (la trasmissione piu' recente vince).
  function roleOf(st, id) {
    if (st.selected) return st.selected.roles[id] || null;   // replay: contano solo i ruoli dell'evento scelto
    var evs = Object.keys(st.active).map(function (k) { return st.active[k]; });
    for (var i = evs.length - 1; i >= 0; i--) if (evs[i].roles[id]) return evs[i].roles[id];
    return null;
  }

  // Vista di un telefono SENZA Internet: sente solo la radio entro radiusKm. Ritorna il rapporto come lo vede,
  // senza tratti Internet, reflector, nodi in uscita ne' destinatario raggiunto via rete; null se non sente nulla.
  function localReport(rep, stations, me, radiusKm) {
    var chain = [rep.src].concat(rep.hops || []);
    var heard = chain.filter(function (id) { return stations[id] && distKm(stations[id], me) <= radiusKm; });
    if (!heard.length) return null;
    var out = {};
    Object.keys(rep).forEach(function (k) { out[k] = rep[k]; });
    out.internet = false; out.tx_nodes = []; out.dst_node = null;
    if (rep.internet) out.dst = null;
    out.heard = heard;
    return out;
  }

  function describePath(st, ev) {
    var name = function (id) { var s = st.stations[id]; return s ? s.name : id; };
    var seq = [ev.rep.src].concat(ev.rep.hops || []);
    if (ev.internet) seq.push(REFLECTOR_ID);
    var s = seq.map(name).join(' → ');
    if (ev.internet && (ev.rep.tx_nodes || []).length) {
      s += ' → ' + ev.rep.tx_nodes.map(name).join(', ');
    }
    if (ev.rep.dst) s += ' → ' + name(ev.rep.dst);
    return s;
  }

  var api = {
    REFLECTOR_ID: REFLECTOR_ID, buildLinks: buildLinks, buildRoles: buildRoles, usesInternet: usesInternet,
    locator: locator, parseRubrica: parseRubrica, lookupCall: lookupCall, fromLocator: fromLocator, decodePos7: decodePos7, distKm: distKm, localReport: localReport, createState: createState, setStation: setStation,
    startReport: startReport, endReport: endReport, roleOf: roleOf, describePath: describePath
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = api; else root.MappaCore = api;
})(typeof window !== 'undefined' ? window : this);
