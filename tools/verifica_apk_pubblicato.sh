#!/bin/sh
# Controlla il file che l'UTENTE scarica davvero (il rilascio fisso `chat-dev`), non quello che la CI dice di aver costruito (CLAUDE.md, «app e versione», 25/12/2026).
# Scarica l'APK dall'indirizzo stabile e dice la versione che contiene; con un numero come argomento fallisce se non coincide con quello atteso.
#   sh tools/verifica_apk_pubblicato.sh [versione_attesa]
# Serve python3 con androguard (pip install androguard); in alternativa, sul PC con Android SDK, `aapt2 dump badging`.
set -eu
URL="https://github.com/IU5HJU/VoLoRa-v3/releases/download/chat-dev/VoLoRa-Chat.apk"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
curl -sSL -m 180 -o "$T/a.apk" "$URL"
python3 - "$T/a.apk" "${1:-}" <<'PY'
import sys, logging
logging.disable(logging.CRITICAL)
try:
    from loguru import logger; logger.remove()
except Exception:
    pass
from androguard.core.apk import APK
a = APK(sys.argv[1]); n = a.get_androidversion_name(); c = a.get_androidversion_code()
print("APK pubblicato: pacchetto %s, versione %s (codice %s), %d byte" % (a.get_package(), n, c, len(open(sys.argv[1], 'rb').read())))
if sys.argv[2] and sys.argv[2] != n:
    print("ERRORE: attesa la versione %s" % sys.argv[2]); sys.exit(1)
PY
