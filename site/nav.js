// La barra di navigazione del sito (stessa su ogni pagina, un solo posto da modificare): Home, Installa e configura, I modi radio (la pagina «Telefono e app» e' stata tolta il 25/12/2026: l'app e' VoLoRa Chat). Non compare nell'app Android (la pagina del telefono e' li' da sola).
(function () {
  if (location.protocol === 'file:' || window.Capacitor || window.__noNav) return;
  var pagine = [['index.html', 'Home'], ['configura.html', 'Installa e configura'], ['modi.html', 'I modi radio']];
  var cur = location.pathname.split('/').pop() || 'index.html';
  if (cur === 'scheda.html' || cur === 'firmware-v3.html') cur = 'configura.html';
  var nav = document.createElement('nav'); nav.setAttribute('aria-label', 'Il sito VoLoRa V3');
  nav.style.cssText = 'display:flex;flex-wrap:wrap;gap:.3em .9em;align-items:center;padding:8px 16px;border-bottom:1px solid var(--line,#d5dae0);background:var(--card,#fff);font:15px/1.4 system-ui,sans-serif';
  var b = document.createElement('strong'); b.textContent = 'VoLoRa V3'; b.style.cssText = 'margin-right:.6em'; nav.appendChild(b);
  pagine.forEach(function (p) {
    var a = document.createElement('a'); a.href = p[0]; a.textContent = p[1];
    a.style.cssText = 'text-decoration:none;padding:2px 2px;color:var(--accent,#0b5fc2);' + (p[0] === cur ? 'font-weight:700;border-bottom:2px solid currentColor' : '');
    if (p[0] === cur) a.setAttribute('aria-current', 'page');
    nav.appendChild(a);
  });
  document.body.insertBefore(nav, document.body.firstChild);
})();
