#!/usr/bin/env python3
"""Genera firmware/v3/src/nodo_page.h dalla pagina firmware/v3/web/nodo.html (la pagina di configurazione del nodo sulla rete di casa, servita dalla scheda) e archivio_page.h da archivio.html (l'archivio delle foto, a parte, dal 17/12/2026).
    gen_nodo_page.py [--check]    --check: fallisce se il file generato non e' aggiornato (lo usa il test)"""
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
PAGES = [("nodo.html", "nodo_page.h", "kNodoPage", "La pagina di configurazione del nodo sulla rete di casa (nodo_web.h, main_nodo.cpp)."),
         ("archivio.html", "archivio_page.h", "kArchivioPage", "La pagina dell'archivio delle foto e dei file sulla SD, a parte (main_nodo.cpp): non legge niente da sola.")]


def build(entry):
    src, dst, var, doc = entry
    html = open(os.path.join(ROOT, "firmware", "v3", "web", src), encoding="utf-8").read().strip()
    assert ')HTML"' not in html
    return ("// GENERATO da tools/gen_nodo_page.py da firmware/v3/web/%s: non modificare a mano.\n// %s\n#pragma once\n\n" % (src, doc) +
            'static const char %s[] = R"HTML(' % var + html + ')HTML";\n')


if __name__ == "__main__":
    bad = False
    for e in PAGES:
        out = build(e)
        dst = os.path.join(ROOT, "firmware", "v3", "src", e[1])
        if "--check" in sys.argv:
            ok = os.path.exists(dst) and open(dst, encoding="utf-8").read() == out
            print(e[1] + (" aggiornato" if ok else " NON aggiornato: lancia tools/gen_nodo_page.py"))
            bad = bad or not ok
        else:
            open(dst, "w", encoding="utf-8").write(out)
            print("scritto", dst, len(out), "byte")
    sys.exit(1 if bad else 0)
