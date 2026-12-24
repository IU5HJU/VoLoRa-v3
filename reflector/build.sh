#!/usr/bin/env bash
# Costruisce il reflector V3 con la mappa pubblica (e prova le sue regole) applicando reflector/v3.patch, nodi.patch, mappa.patch, collettore.patch, zone.patch, tracce.patch, qualita.patch, posizioni.patch, collegamenti.patch e copertura.patch (+ zone_files.h) ai file della v2 del submodule, in una
# cartella di compilazione: il submodule non si tocca.
#   reflector/build.sh <cartella-di-compilazione> [cartella-della-v2]
# Produce <cartella>/build/vlreflector (il reflector V3, stesse opzioni della v2, in piu' --public-apk URL e la pagina <porta pubblica>/mappa) e
# <cartella>/build/test_reflector_v3 (prove in C++, con ASan e UBSan).
# Dal 07/12/2026 il submodule e' alzato alla v2 con le posizioni di stazioni e nodi (2d78859): v3.patch rifatta su quella versione.
# Se la v2 cambia i file toccati dalle patch, `patch` fallisce: e' voluto (la CI lo segnala).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${1:?cartella di compilazione}
v2=${2:-$here/../third_party/VoLoRa-v2}
test -f "$v2/lib/voicecore/node_link.cpp" || { echo "manca il submodule della v2 in $v2" >&2; exit 1; }
rm -rf "$out"; mkdir -p "$out"
cp -r "$v2/." "$out/"
rm -rf "$out/.git" "$out/build"
patch -p1 -d "$out" < "$here/v3.patch" > /dev/null
patch -p1 -d "$out" < "$here/mappa.patch" > /dev/null
patch -p1 -d "$out" < "$here/collettore.patch" > /dev/null   # percorsi delle buste V3 (mappa)
cp "$here/zone_files.h" "$out/tools/zone_files.h"   # pacchetti di zona dalla porta pubblica (--zone-dir)
patch -p1 -d "$out" < "$here/zone.patch" > /dev/null
patch -p1 -d "$out" < "$here/tracce.patch" > /dev/null   # registro delle posizioni (tracce della mappa pubblica, 15/12/2026)
patch -p1 -d "$out" < "$here/qualita.patch" > /dev/null   # tolleranza del 5% sulle perdite in radio nel giudizio di qualita (17/12/2026)
patch -p1 -d "$out" < "$here/posizioni.patch" > /dev/null   # REFL_POSIZIONE (83): mobili sentite da un nodo, nella traccia della mappa (18/12/2026)
patch -p1 -d "$out" < "$here/copertura.patch" > /dev/null   # coperture dei nodi: archivio su disco, rotazione di 6 mesi, /copertura/... (18/12/2026)
patch -p1 -d "$out" < "$here/collegamenti.patch" > /dev/null   # REFL_COLLEGAMENTO (84): due mobili collegate in voce diretta, `links` in /status.json (19/12/2026)
patch -p1 -d "$out" < "$here/nodi.patch" > /dev/null   # REFL_NODI_RICHIESTA (85) / REFL_NODI (86): la lista dei nodi collegati, a richiesta di un nodo V3 (25/12/2026)
patch -p1 -d "$out" < "$here/memoria.patch" > /dev/null   # memoria a 24 ore dell'ultimo nodo che ha sentito una stazione; ESITO consegnato vecchio (3) (25/12/2026)
python3 "$here/gen_map_header.py" "$out/tools/vlreflector_map.h"   # pagina /mappa (sola visualizzazione): pagina e Leaflet diventano stringhe C++
cd "$out"
make build/vlreflector > /dev/null
# le prove: il reflector e i suoi moduli (la v2 non deve cambiare comportamento con le patch)
L=lib/voicecore
SRC="$L/admin_auth.cpp $L/http_mini.cpp $L/packet.cpp $L/position.cpp $L/reflector_config.cpp $L/reflector_core.cpp $L/node_link.cpp $L/sha256.cpp $L/node_info.cpp $L/quality_report.cpp $L/aprs_gate.cpp"
g++ -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I"$L" -Itests -o build/test_reflector_v3 "$here/tests/test_reflector_v3.cpp" $SRC
g++ -std=c++17 -Wall -Wextra -O1 -g -fsanitize=undefined -Itools -o build/test_track_store "$here/tests/test_track_store.cpp"      # senza AddressSanitizer: su alcuni runner (kernel con ASLR piu' ampia) l'ASan di gcc 12 muore subito con DEADLYSIGNAL (15/12/2026)
build/test_track_store
g++ -std=c++17 -Wall -Wextra -O1 -g -fsanitize=undefined -Itools -o build/test_coverage_store "$here/tests/test_coverage_store.cpp"      # archivio delle coperture (come track_store: senza AddressSanitizer)
build/test_coverage_store
g++ -std=c++17 -Wall -Wextra -O1 -g -fsanitize=undefined -Itools -o build/test_link_store "$here/tests/test_link_store.cpp"      # registro dei collegamenti in voce diretta
build/test_link_store
for t in test_reflector_core test_node_link; do
  g++ -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I"$L" -Itests -o build/$t tests/$t.cpp $SRC
done
echo "costruito: $out/build/vlreflector e $out/build/test_reflector_v3"
