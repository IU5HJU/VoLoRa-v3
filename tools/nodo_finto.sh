#!/bin/sh
# Compila il NODO FINTO per il PC (firmware/v3/tests/nodo_finto_cli.cpp) e lo lancia con gli argomenti dati.
#   sh tools/nodo_finto.sh --host iu5hju.ddns.net --port 5400 --id 21 --key <32 cifre esadecimali> --call IK5TEST/N --hear IK5TEST --yes --out /tmp/ricevuti
# Serve g++. Non e' firmware: collega un secondo nodo (senza radio) al reflector, per provare l'invio di testi, file e immagini fra nodi.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN="${TMPDIR:-/tmp}/nodo_finto"
if [ ! -x "$BIN" ] || [ "$ROOT/firmware/v3/tests/nodo_finto_cli.cpp" -nt "$BIN" ] || [ "$ROOT/firmware/v3/src/node_net.h" -nt "$BIN" ]; then
  g++ -std=c++17 -O1 -I "$ROOT/firmware/v3/lib" -o "$BIN" "$ROOT/firmware/v3/tests/nodo_finto_cli.cpp"
fi
exec "$BIN" "$@"
