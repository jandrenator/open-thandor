#!/usr/bin/env bash
# Bilder des Setups im Thandor-Stil aus einem Ordner mit Vorlagen (nicht im Repo, Grafik des Originalspiels):
#   startbild.png (Autostart der CD, 799x609), cover.png (CD-Huelle), spiel1.png spiel2.png spiel3.png (Szenen aus
#   dem Spiel), thandor.ttf (Schrift aus engine\font.gfx, siehe make_font.py)
#   setupbilder.sh VORLAGEN AUSGABE   -> willkommen.bmp fertig.bmp kopf-*.bmp thandor.ttf start-setup.bmp start-update.bmp
set -euo pipefail
SRC="$1"; OUT="$2"; HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
mkdir -p "$OUT"
FONT="$SRC/thandor.ttf"; GOLD='#e8d8a8'; GRAU='#b8b8b8'
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT

# Willkommen (164x314): oben die CD-Huelle, darunter eine Szene, zum Text hin dunkel
convert "$SRC/cover.png" -crop 235x236+4+2 +repage -resize 164x164! "$T/cover.png"
convert "$SRC/spiel3.png" -crop 1100x1100+700+150 +repage -resize 164x150! -fill black -colorize 25% "$T/szene.png"
convert "$T/cover.png" "$T/szene.png" -append -type TrueColor "BMP3:$OUT/willkommen.bmp"
# Fertig (164x314): Szene aus spiel2
convert "$SRC/spiel2.png" -crop 640x1225+380+60 +repage -resize 164x314! -type TrueColor "BMP3:$OUT/fertig.bmp"

# Kopfleisten (497x57): Szene, links abgedunkelt, Titel und Untertitel in der Thandor-Schrift, rechts das Logo
kopf() { # quelle crop titel untertitel ausgabe
  convert "$SRC/$1" -crop "$2" +repage -resize 497x57^ -gravity center -extent 497x57 \
    \( -size 57x497 gradient:'rgba(0,0,0,0.92)-rgba(0,0,0,0.25)' -rotate 90 \) -compose over -composite \
    \( "$HERE/thjandor-logo.png" -resize 51x51 \) -gravity east -geometry +4+0 -compose over -composite \
    -gravity northwest +antialias -font "$FONT" -fill "$GOLD" -pointsize 30 -annotate +10+3 "$3" \
    -fill "$GRAU" -pointsize 15 -annotate +12+37 "$4" -type TrueColor "BMP3:$5"
}
kopf spiel1.png 2276x262+0+330 "Zielordner" "Wohin soll ThJaNDoR installiert werden?" "$OUT/kopf-ziel.bmp"
kopf spiel2.png 2000x233+0+520 "Auswahl" "Was soll installiert werden?" "$OUT/kopf-auswahl.bmp"
kopf spiel3.png 2559x298+0+380 "Installation" "ThJaNDoR wird installiert ..." "$OUT/kopf-install.bmp"
kopf spiel1.png 2276x262+0+330 "Thandor-Ordner" "Wo ist Thandor installiert?" "$OUT/kopf-patchziel.bmp"
kopf spiel2.png 2000x233+0+520 "Installation" "ThJaNDoR wird eingespielt ..." "$OUT/kopf-patchinstall.bmp"
kopf spiel3.png 2559x298+0+380 "Fertig" "Alle Dateien sind installiert." "$OUT/kopf-fertig.bmp"
kopf spiel3.png 2559x298+0+380 "Fertig" "Der Patch ist eingespielt." "$OUT/kopf-patchfertig.bmp"
kopf spiel1.png 2276x262+0+330 "Deinstallation" "ThJaNDoR wird entfernt" "$OUT/kopf-deinstall.bmp"
cp "$FONT" "$OUT/thandor.ttf"

SCHRIFT="$FONT" bash "$HERE/startbild.sh" "$SRC/startbild.png" "Installieren" "$OUT/start-setup.bmp"
SCHRIFT="$FONT" bash "$HERE/startbild.sh" "$SRC/startbild.png" "Patch installieren" "$OUT/start-update.bmp"
