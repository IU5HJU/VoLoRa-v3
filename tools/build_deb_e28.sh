#!/bin/sh
# Costruisce il pacchetto Ubuntu/Debian del programma di configurazione dei moduli E28 (tools/e28_config.py): packaging/e28-config_<versione>_all.deb
# Python puro (Architecture: all): vale per qualunque Ubuntu con python3, python3-tk e python3-serial. Uso: sh tools/build_deb_e28.sh
set -e
umask 022
VER="${1:-0.1.0}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/packaging/e28-config_${VER}_all.deb"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
P="$W/e28-config"
LIB="$P/usr/lib/e28-config"
mkdir -p "$P/usr/share/man/man1" "$LIB/tools" "$LIB/app/volora_misure" "$LIB/docs/misure" "$P/usr/bin" "$P/usr/share/applications" "$P/usr/share/doc/e28-config" "$P/DEBIAN"
for f in e28_config.py e28_spettro.py ebyte_e28.py uart_frame.py frame_mesh.py; do install -m 644 "$ROOT/tools/$f" "$LIB/tools/$f"; done
install -m 644 "$ROOT/app/volora_misure/__init__.py" "$ROOT/app/volora_misure/uartlink.py" "$LIB/app/volora_misure/"
install -m 644 "$ROOT/docs/misure/rssi-2026-12-12.csv" "$LIB/docs/misure/"
cat > "$P/usr/bin/e28-config" <<'EOS'
#!/bin/sh
exec /usr/bin/python3 /usr/lib/e28-config/tools/e28_config.py "$@"
EOS
chmod 755 "$P/usr/bin/e28-config"
cat > "$P/usr/share/applications/e28-config.desktop" <<'EOS'
[Desktop Entry]
Type=Application
Name=Moduli E28 2,4 GHz
Comment=Configura i moduli Ebyte E28 e mostra lo spettro 2400-2500 MHz con i canali Wi-Fi
Exec=e28-config
Icon=network-wireless
Terminal=false
Categories=Utility;HamRadio;
EOS
install -m 644 "$ROOT/docs/e28-riferimento.md" "$P/usr/share/doc/e28-config/e28-riferimento.md"
cat > "$P/usr/share/doc/e28-config/README" <<'EOS'
e28-config: configurazione dei moduli Ebyte E28-2G4T27SX a 2,4 GHz (progetto VoLoRa V3, IU5HJU).
Avvio: e28-config (o l'icona «Moduli E28 2,4 GHz»). Parametri e stato delle prove: e28-riferimento.md.
Per usare le porte seriali l'utente deve far parte del gruppo dialout: sudo usermod -aG dialout $USER, poi riaccedere.
Il programma e' provato con moduli finti; la sua prova con moduli veri e' indicata in e28-riferimento.md.
Sorgenti: https://github.com/IU5HJU/VoLoRa-v3 (tools/e28_config.py)
EOS
cat > "$P/usr/share/doc/e28-config/copyright" <<'EOS'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: VoLoRa-v3
Source: https://github.com/IU5HJU/VoLoRa-v3

Files: *
Copyright: 2026 IU5HJU
License: GPL-3+
 Questo programma e' software libero: puoi ridistribuirlo e modificarlo secondo i termini della GNU General Public License
 come pubblicata dalla Free Software Foundation, versione 3 o (a tua scelta) successiva.
 Il testo completo si trova in /usr/share/common-licenses/GPL-3.
EOS
printf 'e28-config (%s) unstable; urgency=low\n\n  * Prima versione del pacchetto (12/12/2026).\n\n -- IU5HJU <iu5hju@example.org>  Sat, 12 Dec 2026 18:00:00 +0000\n' "$VER" | gzip -9n > "$P/usr/share/doc/e28-config/changelog.gz"
cat > "$P/DEBIAN/postinst" <<'EOS'
#!/bin/sh
set -e
umask 022
echo "e28-config: per usare le porte seriali l'utente deve essere nel gruppo dialout (sudo usermod -aG dialout \$USER, poi riaccedere)."
exit 0
EOS
chmod 755 "$P/DEBIAN/postinst"
cat <<'EOS' | gzip -9n > "$P/usr/share/man/man1/e28-config.1.gz"
.TH E28-CONFIG 1 "12 dicembre 2026" "e28-config" "Comandi"
.SH NOME
e28-config \- configura i moduli Ebyte E28 a 2,4 GHz e mostra lo spettro con i canali Wi-Fi
.SH SINTASSI
.B e28-config
.SH DESCRIZIONE
Programma grafico: legge e scrive la configurazione dei moduli E28-2G4T27SX (frequenza in MHz), indica i ponticelli dei modi, misura l'RSSI del canale e prova il collegamento. Vedere /usr/share/doc/e28-config/e28-riferimento.md.
EOS
SIZE=$(du -sk "$P/usr" | cut -f1)
cat > "$P/DEBIAN/control" <<EOS
Package: e28-config
Version: $VER
Section: hamradio
Priority: optional
Architecture: all
Depends: python3 (>= 3.8), python3-tk, python3-serial
Recommends: network-manager
Installed-Size: $SIZE
Maintainer: IU5HJU <iu5hju@example.org>
Homepage: https://github.com/IU5HJU/VoLoRa-v3
Description: configurazione dei moduli Ebyte E28 a 2,4 GHz con spettro
 Programma grafico per configurare i moduli Ebyte E28-2G4T27SX (UART):
 legge e scrive la configurazione (frequenza in MHz), guida i ponticelli
 dei modi, misura l'RSSI del canale e prova il collegamento.
 Mostra lo spettro 2400-2500 MHz con le reti Wi-Fi viste dal computer e
 i canali Wi-Fi 1-13. Progetto VoLoRa V3 (radioamatori).
EOS
mkdir -p "$ROOT/packaging"
dpkg-deb --root-owner-group --build "$P" "$OUT" >/dev/null
echo "$OUT"
