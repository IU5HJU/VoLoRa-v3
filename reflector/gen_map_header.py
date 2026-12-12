#!/usr/bin/env python3
"""Genera tools/vlreflector_map.h (pagina /mappa del reflector): la pagina, Leaflet e il suo CSS diventano stringhe C++.
   gen_map_header.py <uscita.h>   (legge reflector/mappa_pubblica.html e site/vendor/leaflet/)"""
import os, sys
here = os.path.dirname(os.path.abspath(__file__))
root = os.path.join(here, '..')
def lit(name, text, tag):
    assert (')' + tag + '"') not in text
    chunks = [text[i:i + 30000] for i in range(0, len(text), 30000)] or ['']
    body = '\n'.join('R"%s(%s)%s"' % (tag, c, tag) for c in chunks)
    return 'static const char %s[] =\n%s;\n' % (name, body)
def rd(*p):
    with open(os.path.join(root, *p), encoding='utf-8') as f: return f.read()
out = ['// Generato da reflector/gen_map_header.py: NON modificare a mano.\n#pragma once\n',
       'static const char kMapCsp[] = "Content-Security-Policy: default-src \'self\'; style-src \'self\' \'unsafe-inline\'; script-src \'self\' \'unsafe-inline\'; img-src \'self\' data: https://tile.openstreetmap.org; connect-src \'self\'; frame-ancestors \'none\'\\r\\nCache-Control: no-store\\r\\n";\n',
       lit('kMapPage', rd('reflector', 'mappa_pubblica.html').replace('<!--TRACCE-->', '<script>' + rd('site', 'mappa-tracce.js') + '</script>'), 'VLMAP'),     # le tracce (site/mappa-tracce.js) dentro la pagina: nessun file in piu' da servire
       lit('kLeafletJs', rd('site', 'vendor', 'leaflet', 'leaflet.js'), 'VLMAP'),
       lit('kLeafletCss', rd('site', 'vendor', 'leaflet', 'leaflet.css'), 'VLMAP')]
with open(sys.argv[1], 'w', encoding='utf-8') as f: f.write(''.join(out))
