#!/usr/bin/env python3
"""Mockup dell'indicatore «GPS di bordo ha il fix» sull'OLED della mobile V3 in voce standard (21/12/2026, studio con l'autore).

Disegna la schermata A RIPOSO in voce standard (riga in alto «CALL 433.475» + lettera S, ASCOLTO grande, «Premi PTT per parlare», «Menu: Voce diretta», «Vol 7/10» e batteria)
con tre proposte per l'indicatore, ognuna in tre stati: GPS spento (o T3 senza GPS), GPS acceso senza fix, FIX. E' UN MOCKUP a mano con le coordinate di display_draw.h: non e' la foto di uno schermo.
Uso:  python3 tools/render_fix_oled.py PERCORSO/glcdfont.c [uscita.png]"""
import importlib.util, os, sys
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("v2render", os.path.join(HERE, "..", "third_party", "VoLoRa-v2", "tools", "render_display.py"))
v2 = importlib.util.module_from_spec(spec); spec.loader.exec_module(v2)

BADGE_S = v2.BADGES["S"]

def base(font, call="IU5HJU"):
    o = v2.Oled(font)
    o.set_size(1); o.set_cursor(0, 0); o.write(f"{call} 433.475")
    for y, row in enumerate(BADGE_S):
        for x, ch in enumerate(row):
            if ch == "X": o.px[y][118 + x] = True
    o.hline(0, 10, 128)
    v2.big_text(o, 16, "ASCOLTO")
    o.set_size(1); o.set_cursor(0, 38); o.write("Premi PTT per parlare")
    o.set_cursor(0, 47); o.write("Menu: Voce diretta")
    o.set_cursor(0, 56); o.write("Vol 7/10")
    t = "(Batt=4.12V)"; o.set_cursor(128 - len(t) * 6, 56); o.write(t)
    return o

def text_inverse(font, o, x, y, s, pad=1):
    """testo in negativo dentro un riquadro pieno"""
    w = len(s) * 6 - 1 + 2 * pad
    o.fill_rect(x, y, w, 9)
    t = v2.Oled(font); t.set_size(1); t.set_cursor(0, 0); t.write(s)
    for yy in range(8):
        for xx in range(len(s) * 6):
            if t.px[yy][xx]: o.px[y + 1 + yy][x + pad + xx] = False

def text_plain(font, o, x, y, s):
    o.set_size(1); o.set_cursor(x, y); o.write(s)

def dot(o, cx, cy, filled):
    r = 3
    for y in range(-r, r + 1):
        for x in range(-r, r + 1):
            d = x * x + y * y
            if (filled and d <= r * r + 1) or (not filled and r * r - r <= d <= r * r + 1):
                o.px[cy + y][cx + x] = True

# stato: 'off' (GPS spento / T3), 'cerco', 'fix'
def opt_fixtext(font, st, call):
    o = base(font, call)
    if st == "fix": text_inverse(font, o, 96, 0, "FIX")                 # riquadro pieno, lettere in negativo: si vede anche da lontano
    elif st == "cerco": text_plain(font, o, 97, 1, "gps")
    return o

def opt_dot(font, st, call):
    o = base(font, call)
    if st == "fix": dot(o, 108, 4, True)                                  # pallino pieno
    elif st == "cerco": dot(o, 108, 4, False)                             # pallino vuoto (a schermo vero: lampeggia)
    return o

def opt_gpsbox(font, st, call):
    o = base(font, call)
    if st == "fix": text_inverse(font, o, 96, 0, "GPS")                   # GPS in negativo = ha il fix
    elif st == "cerco": text_plain(font, o, 97, 1, "GPS"); o.hline(96, 9, 20)   # GPS normale sottolineato = cerca i satelliti
    return o

def to_image(o, scale=4):
    im = Image.new("RGB", (v2.W * scale, v2.H * scale), (8, 12, 20)); d = ImageDraw.Draw(im)
    for y in range(v2.H):
        for x in range(v2.W):
            if o.px[y][x]: d.rectangle([x * scale, y * scale, (x + 1) * scale - 1, (y + 1) * scale - 1], fill=(120, 200, 255))
    return im

def main():
    font = v2.load_font(sys.argv[1])
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, "..", "docs", "images", "display-v3-fix-gps.png")
    rows = [("1  testo FIX in riquadro pieno (fix) / «gps» normale (cerca) / niente (spento)", opt_fixtext),
            ("2  pallino: pieno = fix, vuoto = cerca (lampeggia), niente = spento", opt_dot),
            ("3  GPS in riquadro pieno = fix, GPS sottolineato = cerca, niente = spento", opt_gpsbox)]
    cols = [("GPS spento / T3", "off"), ("GPS acceso, senza fix", "cerco"), ("FIX preso", "fix")]
    scale, pad, capH = 4, 12, 24
    w = 3 * (v2.W * scale + pad) + pad
    h = len(rows) * (v2.H * scale + capH + pad) + pad + 2 * (v2.H * scale + capH + pad) // 1
    im = Image.new("RGB", (w, h), (30, 34, 44)); d = ImageDraw.Draw(im); f = ImageFont.load_default(); y = pad
    for title, fn in rows:
        d.text((pad, y), title, fill=(255, 255, 255), font=f)
        for i, (_, st) in enumerate(cols):
            d.text((pad + i * (v2.W * scale + pad), y + 11), cols[i][0], fill=(190, 200, 215), font=f)
            im.paste(to_image(fn(font, st, "IU5HJU"), scale), (pad + i * (v2.W * scale + pad), y + capH))
        y += v2.H * scale + capH + pad
    d.text((pad, y), "Caso peggiore: nominativo di 9 caratteri (IU5HJU/N1): la riga e' piu' lunga, restano 16 px", fill=(255, 255, 255), font=f)
    for i, fn in enumerate([opt_fixtext, opt_dot, opt_gpsbox]):
        im.paste(to_image(fn(font, "fix", "IU5HJU/N1"), scale), (pad + i * (v2.W * scale + pad), y + capH))
    im = im.crop((0, 0, w, y + capH + v2.H * scale + pad))
    im.save(out); print("scritto", out)

if __name__ == "__main__":
    main()
