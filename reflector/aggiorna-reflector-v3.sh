#!/bin/bash
# Aggiorna il reflector V3 sul server con UN comando, senza compilare niente (il server di casa non ha spazio per farlo):
#   ./aggiorna-reflector-v3.sh                      scarica l'ultima versione pubblicata dal sito del progetto, la controlla e la installa
#   ./aggiorna-reflector-v3.sh --file ./vlreflector --sha256 HASH      installa un file gia' scaricato (HASH = impronta SHA256 attesa)
#   ./aggiorna-reflector-v3.sh --url https://.../reflector              altra cartella da cui scaricare (con vlreflector e SHA256SUMS)
#   ./aggiorna-reflector-v3.sh --ripristina         torna al programma di prima dell'ultimo aggiornamento
#   ./aggiorna-reflector-v3.sh --ripristina-v2      torna al reflector V2 standard salvato prima della prima installazione V3
#   ./aggiorna-reflector-v3.sh --prova              fa i controlli senza fermare ne' cambiare niente
# Cosa fa, in ordine: scarica; controlla l'impronta SHA256; prova che il programma parta e abbia l'HTTPS; si ferma se e' gia' lo stesso;
# tiene una copia del programma in uso; ferma il servizio, copia, riavvia; se il servizio non e' "active" dopo il riavvio rimette da solo
# il programma di prima. I dati e la configurazione (/var/lib/vlreflector, il servizio systemd) non si toccano mai.
# Variabili (solo per le prove o per un'installazione diversa): VL_SUDO, VL_ATTESA (secondi di attesa dopo il riavvio, 4), VL_DIR (di base /opt/vlreflector), VL_SERVICE (vlreflector), VL_BASE (indirizzo di base).
# Questo script non cambia la v2: sta nel repository V3 (reflector/) e si pubblica sul sito accanto al programma.
set -u
DIR="${VL_DIR:-/opt/vlreflector}"
SERVICE="${VL_SERVICE:-vlreflector}"
BASE="${VL_BASE:-https://iu5hju.github.io/VoLoRa-v3/reflector}"
BIN="$DIR/vlreflector"
PREC="$DIR/vlreflector.precedente"
V2="$DIR/vlreflector.v2-standard"
FILE=""; SHA=""; PROVA=0; MODO=aggiorna
while [ $# -gt 0 ]; do
  case "$1" in
    --file) FILE="${2:-}"; shift 2 ;;
    --sha256) SHA="${2:-}"; shift 2 ;;
    --url) BASE="${2:-}"; shift 2 ;;
    --ripristina) MODO=ripristina; shift ;;
    --ripristina-v2) MODO=ripristina-v2; shift ;;
    --prova) PROVA=1; shift ;;
    -h|--help) sed -n 2,14p "$0"; exit 0 ;;
    *) echo "opzione sconosciuta: $1 (vedi --help)" >&2; exit 2 ;;
  esac
done
say() { echo "• $*"; }
die() { echo "ERRORE: $*" >&2; exit 1; }
# sudo solo se non si e' root; VL_SUDO (anche vuota) lo impone o lo toglie: serve alle prove, che usano un systemctl finto
if [ "${VL_SUDO+x}" = x ]; then SUDO="$VL_SUDO"; elif [ "$(id -u)" = 0 ]; then SUDO=""; else SUDO=sudo; fi

attiva_e_controlla() {   # riavvia il servizio e dice se e' "active" dopo qualche secondo
  $SUDO systemctl start "$SERVICE" || return 1
  sleep "${VL_ATTESA:-4}"
  [ "$(systemctl is-active "$SERVICE" 2>/dev/null)" = active ]
}
metti() {   # metti <programma>: ferma, copia, riavvia (non controlla)
  $SUDO systemctl stop "$SERVICE" || die "non riesco a fermare $SERVICE"
  $SUDO cp "$1" "$BIN" || return 1
}

if [ "$MODO" != aggiorna ]; then
  SRC="$PREC"; [ "$MODO" = ripristina-v2 ] && SRC="$V2"
  [ -f "$SRC" ] || die "manca $SRC: niente da ripristinare"
  [ "$PROVA" = 1 ] && { say "prova: rimetterei $SRC al posto di $BIN"; exit 0; }
  say "ripristino da $SRC"
  metti "$SRC" || die "copia non riuscita"
  attiva_e_controlla || die "il servizio non e' attivo dopo il ripristino: guarda 'journalctl -u $SERVICE -n 30 --no-pager'"
  say "fatto: $SERVICE attivo con il programma di $SRC"
  exit 0
fi

[ -x "$BIN" ] || die "non trovo il reflector in uso ($BIN)"
T=$(mktemp -d "${TMPDIR:-$HOME}/vlagg.XXXXXX") || die "non riesco a creare una cartella temporanea"
trap 'rm -rf "$T"' EXIT

# 1. il programma nuovo e la sua impronta
if [ -n "$FILE" ]; then
  [ -f "$FILE" ] || die "manca il file $FILE"
  cp "$FILE" "$T/vlreflector"
  if [ -z "$SHA" ] && [ -f "$(dirname "$FILE")/SHA256SUMS" ]; then SHA=$(awk '$2=="vlreflector"||$2=="*vlreflector"{print $1}' "$(dirname "$FILE")/SHA256SUMS"); fi
  [ -n "$SHA" ] || die "con --file serve l'impronta: aggiungi --sha256 HASH (o metti SHA256SUMS accanto al file)"
else
  say "scarico da $BASE"
  curl -fsSL --max-time 120 -o "$T/vlreflector" "$BASE/vlreflector" || die "scaricamento non riuscito ($BASE/vlreflector): internet, indirizzo, o il programma non e' ancora pubblicato"
  curl -fsSL --max-time 30 -o "$T/SHA256SUMS" "$BASE/SHA256SUMS" || die "scaricamento dell'impronta non riuscito ($BASE/SHA256SUMS)"
  SHA=$(awk '$2=="vlreflector"||$2=="*vlreflector"{print $1}' "$T/SHA256SUMS")
  [ -n "$SHA" ] || die "SHA256SUMS non contiene vlreflector"
fi
SHA=$(echo "$SHA" | tr 'A-F' 'a-f')
REALE=$(sha256sum "$T/vlreflector" | awk '{print $1}')
[ "$REALE" = "$SHA" ] || die "impronta SHA256 diversa (attesa $SHA, trovata $REALE): non installo niente"
say "impronta SHA256 corretta ($REALE)"

# 2. il programma parte e ha l'HTTPS
chmod 755 "$T/vlreflector"
"$T/vlreflector" --tls-check 2>&1 | grep -q "TLS: si" || die "il programma nuovo non parte su questo sistema o e' senza HTTPS: non installo niente"
say "il programma parte e ha l'HTTPS"

# 3. e' gia' lo stesso?
if cmp -s "$T/vlreflector" "$BIN"; then say "e' gia' installata questa versione: niente da fare"; exit 0; fi
[ "$PROVA" = 1 ] && { say "prova: tutti i controlli passati; installerei la versione nuova (ora non cambio niente)"; exit 0; }

# 4. spazio e copia di ritorno
LIBERI=$(df -Pk "$DIR" | awk 'NR==2{print $4}')
[ "${LIBERI:-0}" -ge 10240 ] || die "meno di 10 MB liberi su $DIR (${LIBERI} kB): non installo niente"
say "copia del programma in uso in $PREC"
$SUDO cp -p "$BIN" "$PREC" || die "non riesco a salvare la copia di ritorno"

# 5. cambio, con ritorno automatico se non parte
say "fermo il servizio e installo (i nodi si ricollegano da soli in pochi secondi)"
if metti "$T/vlreflector" && attiva_e_controlla; then
  say "fatto: $SERVICE attivo con la versione nuova"
  journalctl -u "$SERVICE" -n 6 --no-pager 2>/dev/null | cut -c1-200
  exit 0
fi
echo "ATTENZIONE: il servizio non e' attivo con la versione nuova: rimetto quella di prima" >&2
$SUDO systemctl stop "$SERVICE" 2>/dev/null
$SUDO cp -p "$PREC" "$BIN"
if attiva_e_controlla; then die "versione nuova NON installata: il servizio e' tornato attivo con quella di prima. Guarda 'journalctl -u $SERVICE -n 30 --no-pager'"; fi
die "il servizio non riparte nemmeno con la versione di prima: lancia '$0 --ripristina-v2' e guarda 'journalctl -u $SERVICE -n 30 --no-pager'"
