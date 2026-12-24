#!/usr/bin/env python3
"""Crea un pacchetto MBTiles FINTO per la prova di pagina (solo PC): tessere a tinta unita su una zona piccola. Uso: make_mbtiles.py USCITA.mbtiles [ovest sud est nord]"""
import math, sqlite3, struct, sys, zlib

def png(rgb):
    raw = b''.join(b'\x00' + bytes(rgb) * 256 for _ in range(256))
    def ch(t, d): c = struct.pack('>I', len(d)) + t + d; return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', 256, 256, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw, 9)) + ch(b'IEND', b'')

def tile_xy(lat, lon, z):
    n = 2 ** z; x = int((lon + 180) / 360 * n); f = math.radians(lat)
    y = int((1 - math.log(math.tan(f) + 1 / math.cos(f)) / math.pi) / 2 * n); return x, y

import os
out = sys.argv[1]
if os.path.exists(out): os.remove(out)
w, s, e, n = (map(float, sys.argv[2:6]) if len(sys.argv) >= 6 else (10.99, 43.86, 11.05, 43.89))
db = sqlite3.connect(out); c = db.cursor()
c.execute('CREATE TABLE metadata (name text, value text)'); c.execute('CREATE TABLE tiles (zoom_level integer, tile_column integer, tile_row integer, tile_data blob)')
for k, v in [('name', 'Zona di prova'), ('format', 'png'), ('bounds', '%s,%s,%s,%s' % (w, s, e, n)), ('minzoom', '8'), ('maxzoom', '17'), ('attribution', '© OpenStreetMap contributors')]: c.execute('INSERT INTO metadata VALUES (?,?)', (k, v))
img = png((120, 190, 120))
for z in range(8, 18):
    x0, y1 = tile_xy(s, w, z); x1, y0 = tile_xy(n, e, z)
    for x in range(x0, x1 + 1):
        for y in range(y0, y1 + 1): c.execute('INSERT INTO tiles VALUES (?,?,?,?)', (z, x, 2 ** z - 1 - y, img))
db.commit(); db.close()
