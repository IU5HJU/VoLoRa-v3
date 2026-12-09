#!/usr/bin/env python3
"""Genera firmware/v3/src/nodo_page.h dalla pagina firmware/v3/web/nodo.html (la pagina di configurazione del nodo sulla rete di casa, servita dalla scheda).
    gen_nodo_page.py [--check]    --check: fallisce se il file generato non e' aggiornato (lo usa il test)"""
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
SRC = os.path.join(ROOT, "firmware", "v3", "web", "nodo.html")
DST = os.path.join(ROOT, "firmware", "v3", "src", "nodo_page.h")


def build():
    html = open(SRC, encoding="utf-8").read().strip()
    assert ')HTML"' not in html
    return ("// GENERATO da tools/gen_nodo_page.py da firmware/v3/web/nodo.html: non modificare a mano.\n"
            "// La pagina di configurazione del nodo sulla rete di casa (nodo_web.h, main_nodo.cpp).\n#pragma once\n\n"
            'static const char kNodoPage[] = R"HTML(' + html + ')HTML";\n')


if __name__ == "__main__":
    out = build()
    if "--check" in sys.argv:
        ok = os.path.exists(DST) and open(DST, encoding="utf-8").read() == out
        print("nodo_page.h aggiornato" if ok else "nodo_page.h NON aggiornato: lancia tools/gen_nodo_page.py")
        sys.exit(0 if ok else 1)
    open(DST, "w", encoding="utf-8").write(out)
    print("scritto", DST, len(out), "byte")
