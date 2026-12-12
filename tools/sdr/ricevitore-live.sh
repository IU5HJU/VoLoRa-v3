#!/usr/bin/env bash
# Ricevitore SDR in tempo reale VoLoRa V3 (con il V2 di prima a scelta):
#   chiavetta -> lora_rx.py (demodulatore del v2, non modificato) -> file -> tail -F -> v3_decode.py -> c2dec -> aplay
# Si ferma con Ctrl+C; la cattura resta in ~/catture-sdr/. Servono l'ambiente conda "lora", c2dec e aplay (docs/sdr del v2).
# Provato sul PC senza chiavetta; NON provato in aria.
REPO="$(cd "$(dirname "$(readlink -f "$0")")/../.." && pwd)"
V2SDR="$HOME/VoLoRa/tools/sdr"
RX_DIR="$REPO/third_party/VoLoRa-v2/tools/sdr"
[ -f "$RX_DIR/lora_rx.py" ] || RX_DIR="$V2SDR"
OUT=${OUT:-$HOME/catture-sdr}
mkdir -p "$OUT"
fine() { read -rp "Premi Invio per chiudere"; exit "${1:-0}"; }

echo "=== Ricevitore SDR in tempo reale (VoLoRa V3) ==="
echo "Che cosa ascolti?"
PS3="Scelta: "
select M in "V3 Voce standard (R5, LoRa 250/SF7, Codec2 3200): voce in diretta" \
            "V3 Voce diretta a 1200 (R7, LoRa 250/SF9)" \
            "V3 Voce diretta a 700C (R8, LoRa 125/SF9)" \
            "V3 Gradino di incontro (R10, LoRa 125/SF12): chiamate, testi, beacon" \
            "V3 Un altro gradino LoRa (solo descrizione dei frame)" \
            "V2 (il ricevitore di prima)" "Esci"; do
  case $REPLY in
    1) SF=7;  BW=250000; C2=3200; break ;;
    2) SF=9;  BW=250000; C2=1200; break ;;
    3) SF=9;  BW=125000; C2=700C; break ;;
    4) SF=12; BW=125000; C2=""; break ;;
    5) read -rp "Gradino: 4 (500/SF7), 5 (250/SF7), 6 (250/SF8), 7 (250/SF9), 8 (125/SF9), 9 (125/SF10), 10 (125/SF12): " R
       case $R in
         4) SF=7; BW=500000 ;; 5) SF=7; BW=250000 ;; 6) SF=8; BW=250000 ;; 7) SF=9; BW=250000 ;; 8) SF=9; BW=125000 ;; 9) SF=10; BW=125000 ;; 10) SF=12; BW=125000 ;;
         *) echo "Gradino non valido"; fine 1 ;;
       esac
       C2=""; break ;;
    6) [ -x "$V2SDR/ricevitore-live.sh" ] || { echo "Ricevitore V2 non trovato in $V2SDR"; fine 1; }; exec "$V2SDR/ricevitore-live.sh" ;;
    7) exit 0 ;;
    *) echo "Scelta non valida" ;;
  esac
done
[ -n "$SF" ] || exit 0

[ -f "$RX_DIR/lora_rx.py" ] || { echo "Manca lora_rx.py (serve il repository v2)"; fine 1; }
for c in ~/miniconda3 ~/anaconda3 ~/miniforge3 ~/mambaforge /opt/conda; do
  if [ -f "$c/etc/profile.d/conda.sh" ]; then source "$c/etc/profile.d/conda.sh"; break; fi
done
command -v conda >/dev/null || { echo "conda non trovato"; fine 1; }
conda activate lora || { echo "Ambiente conda 'lora' non trovato"; fine 1; }
if [ -n "$C2" ]; then
  command -v c2dec >/dev/null || { echo "Manca c2dec: sudo apt install codec2"; fine 1; }
  command -v aplay >/dev/null || { echo "Manca aplay: sudo apt install alsa-utils"; fine 1; }
fi

read -rp "Frequenza in MHz [433.475]: " F; F=${F:-433.475}; F=${F/,/.}
read -rp "Guadagno RF in dB [30] (abbassalo se la scheda e' vicina): " G; G=${G:-30}
FREQ=$(awk -v f="$F" 'BEGIN{printf "%d", f*1000000}')
FILE="$OUT/cattura-v3-$(date +%Y%m%d-%H%M%S).txt"
LOG="${FILE%.txt}.log"
: > "$FILE"

# Su Ubuntu 20.04 la libudev di conda non vede la chiavetta: si usano quelle del sistema (come nel ricevitore v2)
LDP=""
for l in /lib/x86_64-linux-gnu/libudev.so.1 /usr/lib/x86_64-linux-gnu/libusb-1.0.so.0 /usr/lib/x86_64-linux-gnu/librtlsdr.so.0; do
  [ -f "$l" ] && LDP="$LDP $l"
done

echo
echo "In ascolto su $F MHz, SF$SF, banda $((BW/1000)) kHz, sync word 0x5D (V3). Ctrl+C per fermare."
echo "Cattura: $FILE"
trap : INT
LD_PRELOAD="$LDP" python3 "$RX_DIR/lora_rx.py" --freq "$FREQ" --sf "$SF" --bw "$BW" --sync-word 0x5D --preamble 8 --gain "$G" --quiet --out "$FILE" >"$LOG" 2>&1 &
RX=$!
sleep 4
if ! kill -0 "$RX" 2>/dev/null; then
  echo "Il ricevitore non e' partito. Ultime righe del registro:"; tail -8 "$LOG"; fine 1
fi
echo "Pronto: fai trasmettere la scheda."
if [ -n "$C2" ]; then
  tail -n0 -F "$FILE" 2>/dev/null | python3 "$REPO/tools/sdr/v3_decode.py" --codec "$C2" | c2dec "$C2" - - | aplay -q -t raw -f S16_LE -r 8000 -c 1
else
  tail -n0 -F "$FILE" 2>/dev/null | python3 "$REPO/tools/sdr/v3_decode.py"
fi
kill "$RX" 2>/dev/null
wait "$RX" 2>/dev/null
trap - INT
echo
echo "Pacchetti nella cattura: $(wc -l < "$FILE")  ($FILE)"
fine
