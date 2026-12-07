#!/usr/bin/env bash
# Costruisce il reflector della v2 CORRENTE con la mappa pubblica (/mappa, sola visualizzazione) e le posizioni in /status.json.
#   reflector/build_mappa.sh <cartella-di-compilazione> <cartella-della-v2-corrente>
# La v2 non si modifica: si copia, si applica reflector/mappa.patch, si genera la pagina e si compila (make build/vlreflector).
# ATTENZIONE: il submodule third_party/VoLoRa-v2 e' fermo a una v2 piu' vecchia, senza posizioni di stazioni e nodi: questa patch vuole la v2 corrente
# (ricostruita il 07/12/2026 da 2d78859); la patch V3 (v3.patch) non si applica ancora a quella versione (vedi docs/mappa-interattiva.md §12).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${1:?cartella di compilazione}
v2=${2:?cartella della v2 corrente}
test -f "$v2/tools/vlreflector.cpp" || { echo "manca la v2 in $v2" >&2; exit 1; }
rm -rf "$out"; mkdir -p "$out"; cp -r "$v2/." "$out/"
patch -p1 -d "$out" < "$here/mappa.patch" > /dev/null
python3 "$here/gen_map_header.py" "$out/tools/vlreflector_map.h"
make -C "$out" build/vlreflector
echo "costruito: $out/build/vlreflector (nuova opzione --public-apk URL; pagina su <porta pubblica>/mappa)"
