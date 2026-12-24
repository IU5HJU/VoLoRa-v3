#!/usr/bin/env bash
# Assembla il sito statico (pagina di installazione del firmware di misura) in una cartella.
#   tools/make_site.sh <cartella-artefatti> <cartella-uscita> <versione> <commit>
# <cartella-artefatti> contiene firmware-t3/, firmware-tbeam1262/ e firmware-tbeam1278/ (come li scarica actions/download-artifact), ognuna con web_factory.bin.
# App Android (facoltativa): <cartella-artefatti>/volora3-apk/VoLoRa-V3.apk -> app/VoLoRa-V3.apk
# Firmware V3: <cartella-artefatti>/firmware-v3-<env>/ con bootloader.bin, partitions.bin, boot_app0.bin, firmware.bin (env: mobile_voce_t3 mobile_voce_tbeam1262 mobile_voce_tbeam1278 mobile_voce_heltec_v3; gli altri ambienti sono abbandonati dal 05/12/2026).
# Struttura prodotta: index.html, firmware-v3.html, version.json, firmware/<scheda>/{web_factory.bin,manifest.json}, firmware-v3/<env>/{4 binari,manifest.json}
# Il firmware di misura non salva impostazioni, quindi si scrive l'immagine intera all'indirizzo 0 (un solo pezzo).
set -euo pipefail
in=${1:?cartella degli artefatti}
out=${2:?cartella di uscita}
version=${3:?versione}
commit=${4:?commit}
here=$(cd "$(dirname "$0")/.." && pwd)

rm -rf "$out"
mkdir -p "$out/firmware"
cp "$here/site/index.html" "$here/site/misura.html" "$here/site/configura.html" "$here/site/nav.js" "$here/site/firmware-v3.html" "$here/site/nodo.html" "$here/site/scheda.html" "$here/site/audio-check.js" "$here/site/modi.html" "$here/site/jpeg_prog.js" "$here/site/sysop.js" "$out/"
# mappa interattiva (prototipo fase 1, dati simulati) e Leaflet incluso nel repository: niente dipendenze da CDN
cp "$here/site/mappa.html" "$here/site/mappa-core.js" "$here/site/mappa-sim.js" "$here/site/mappa-app.js" "$here/site/mappa-tracce.js" "$here/site/mappa-tiles.js" "$out/"
cp -r "$here/site/vendor" "$out/vendor"
# PDF dei modi radio e della negoziazione (link di site/modi.html: pdf/modi-e-negoziazione-v3.pdf)
mkdir -p "$out/pdf" && cp "$here/docs/pdf/modi-e-negoziazione-v3.pdf" "$out/pdf/"
touch "$out/.nojekyll"

for pair in "t3:firmware-t3" "tbeam1262:firmware-tbeam1262" "tbeam1278:firmware-tbeam1278"; do
  board=${pair%%:*}
  art=${pair#*:}
  test -f "$in/$art/web_factory.bin" || { echo "manca $in/$art/web_factory.bin" >&2; exit 1; }
  mkdir -p "$out/firmware/$board"
  cp "$in/$art/web_factory.bin" "$out/firmware/$board/web_factory.bin"
  cat > "$out/firmware/$board/manifest.json" <<JSON
{
  "name": "VoLoRa V3 misura ($board)",
  "version": "$version",
  "new_install_prompt_erase": true,
  "builds": [
    { "chipFamily": "ESP32", "parts": [ { "path": "web_factory.bin", "offset": 0 } ] }
  ]
}
JSON
done

# firmware V3: quattro parti agli indirizzi di sempre (bootloader 0x1000, partizioni 0x8000, boot_app0 0xe000, programma 0x10000), cosi' le impostazioni in NVS (nominativo, accoppiamento) restano
for env in mobile_voce_t3 mobile_voce_tbeam1262 mobile_voce_tbeam1278 mobile_voce_heltec_v3 nodo_t3; do
  art="firmware-v3-$env"
  family=ESP32; boot=4096; [ "$env" = mobile_voce_heltec_v3 ] && { family=ESP32-S3; boot=0; }   # l'ESP32-S3 vuole il bootloader a 0x0
  for f in bootloader.bin partitions.bin boot_app0.bin firmware.bin; do
    test -f "$in/$art/$f" || { echo "manca $in/$art/$f" >&2; exit 1; }
  done
  mkdir -p "$out/firmware-v3/$env"
  cp "$in/$art/bootloader.bin" "$in/$art/partitions.bin" "$in/$art/boot_app0.bin" "$in/$art/firmware.bin" "$out/firmware-v3/$env/"
  [ -f "$in/$art/nodo.vl3f" ] && cp "$in/$art/nodo.vl3f" "$out/firmware-v3/$env/nodo.vl3f"      # la busta del nodo per l'aggiornamento da indirizzo (docs/ota-nodo-v3.md §9)
  [ -f "$in/$art/build.json" ] && cp "$in/$art/build.json" "$out/firmware-v3/$env/build.json"      # numero di compilazione e commit: servono alla busta dell'aggiornamento OTA (tools/ota_image.py, docs/ota-nodo-v3.md)
  cat > "$out/firmware-v3/$env/manifest.json" <<JSON
{
  "name": "VoLoRa V3 firmware V3 ($env)",
  "version": "$version",
  "new_install_prompt_erase": true,
  "builds": [
    { "chipFamily": "$family", "parts": [
      { "path": "bootloader.bin", "offset": $boot },
      { "path": "partitions.bin", "offset": 32768 },
      { "path": "boot_app0.bin", "offset": 57344 },
      { "path": "firmware.bin", "offset": 65536 }
    ] }
  ]
}
JSON
done

# La pagina «Telefono e app» e la VECCHIA app Android non si pubblicano piu' (decisione dell'autore, 25/12/2026): l'app e' VoLoRa Chat (rilascio `chat-dev` su GitHub). Il vecchio indirizzo rimanda alla Home.
cat > "$out/telefono.html" <<'HTML'
<!doctype html>
<html lang="it">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="refresh" content="0; url=index.html">
<title>VoLoRa V3</title>
</head>
<body style="font:16px/1.5 system-ui,sans-serif;max-width:40rem;margin:2rem auto;padding:0 1rem">
<p>La pagina del telefono &egrave; stata sostituita dall&rsquo;app <strong>VoLoRa Chat</strong>: vai alla <a href="index.html">Home</a>.</p>
<script>location.replace('index.html');</script>
</body>
</html>
HTML
if [ -f "$in/volora3-apk/VoLoRa-V3.apk" ]; then
  echo "vecchia app Android costruita ma NON pubblicata (non serve piu' sul sito)"
elif [ -n "${REQUIRE_APK:-}" ]; then
  echo "manca $in/volora3-apk/VoLoRa-V3.apk (REQUIRE_APK): il sito non va pubblicato senza l'app" >&2
  exit 1
fi

# Reflector V3 compilato per Debian 12 (facoltativo): reflector/{vlreflector,SHA256SUMS,v2-commit.txt,aggiorna-reflector-v3.sh}.
# Il server di casa scarica da qui con un solo comando (reflector/aggiorna-reflector-v3.sh).
if [ -f "$in/reflector-v3-debian12/vlreflector" ]; then
  mkdir -p "$out/reflector"
  cp "$in/reflector-v3-debian12/vlreflector" "$in/reflector-v3-debian12/SHA256SUMS" "$out/reflector/"
  [ -f "$in/reflector-v3-debian12/v2-commit.txt" ] && cp "$in/reflector-v3-debian12/v2-commit.txt" "$out/reflector/"
  cp "$(dirname "$0")/../reflector/aggiorna-reflector-v3.sh" "$out/reflector/aggiorna-reflector-v3.sh"
  (cd "$out/reflector" && sha256sum -c SHA256SUMS >/dev/null) || { echo "reflector: SHA256SUMS non corrisponde al programma" >&2; exit 1; }
  echo "reflector V3 incluso: $(wc -c < "$out/reflector/vlreflector") byte"
fi

cat > "$out/version.json" <<JSON
{ "version": "$version", "commit": "$commit" }
JSON
echo "sito in $out (versione $version, commit $commit)"
