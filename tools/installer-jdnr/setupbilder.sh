#!/usr/bin/env bash
# Hintergrundbilder des Setups im Thandor-Stil aus einem Ordner mit Vorlagen (nicht im Repo, Grafik des Originalspiels):
#   startbild.png (Autostart der CD, 799x609), willkommen.png (CD-Huelle quer, mit Platz unten links fuer den Text),
#   nacht.png gefecht.png wueste.png panzer.png basis.png (Szenen aus dem Spiel), thandor.ttf (Schrift, make_font.py)
#   setupbilder.sh VORLAGEN AUSGABE   -> bild-*.bmp (497x361, ganzes Fenster) thandor.ttf start-setup.bmp start-update.bmp
# Jedes Bild fuellt das ganze Setup-Fenster: oben der Kopf (Titel, Logo), in der Mitte die Seite, unten die Knoepfe.
set -euo pipefail
SRC="$1"; OUT="$2"; HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
mkdir -p "$OUT"
FONT="$SRC/thandor.ttf"; GOLD='#e8d8a8'; GRAU='#c8c0a8'
W=497; H=361; KOPF=57; LEISTE=48   # Fenster bei 100 %, Kopf und Knopfleiste (Modern UI)
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT

fuellen() { # quelle zuschnitt(WxH+X+Y oder -) ausgabe -> fuellt W x H
  local crop=(); [[ "$2" != - ]] && crop=(-crop "$2" +repage)
  convert "$SRC/$1" "${crop[@]}" -resize "${W}x${H}^" -gravity center -extent "${W}x${H}" +repage "$3"
}
# weicher dunkler Bereich: Deckkraft MAX, voll links von X1 und unter Y1, auslaufend bis X2 / ueber Y0
schatten() { # x1 x2 y0 y1 max ausgabe
  convert -size ${W}x${H} xc:black -alpha set -channel A \
    -fx "$5*min(1,max(0,($2-i)/($2-$1)))*min(1,max(0,(j-$3)/($4-$3)))" +channel "$6"
}

# Innere Seite: Kopf mit Titel und Logo, die Seite abgedunkelt (Text lesbar), Knopfleiste dunkler
innen() { # quelle zuschnitt abdunkeln titel untertitel ausgabe
  fuellen "$1" "$2" "$T/b.png"
  convert "$T/b.png" \
    \( -size ${W}x$((H-KOPF-LEISTE)) xc:"rgba(0,0,0,$3)" \) -geometry +0+$KOPF -compose over -composite \
    \( -size ${W}x$LEISTE xc:'rgba(0,0,0,0.70)' \) -geometry +0+$((H-LEISTE)) -compose over -composite \
    \( -size ${KOPF}x${W} gradient:'rgba(0,0,0,0.85)-rgba(0,0,0,0.15)' -rotate 90 \) -geometry +0+0 -compose over -composite \
    \( "$HERE/thjandor-logo.png" -resize 51x51 \) -gravity northeast -geometry +4+3 -compose over -composite \
    -gravity northwest -font "$FONT" -fill "$GOLD" -pointsize 32 -annotate +10+4 "$4" \
    -fill "$GRAU" -pointsize 16 -annotate +12+36 "$5" -type TrueColor "BMP3:$6"
}
innen nacht.png - 0.22 "Zielordner" "Wohin soll ThJaNDoR installiert werden?" "$OUT/bild-ziel.bmp"
innen nacht.png - 0.22 "Thandor-Ordner" "Wo ist Thandor installiert?" "$OUT/bild-patchziel.bmp"
innen gefecht.png 485x420+0+0 0.42 "Auswahl" "Was soll installiert werden?" "$OUT/bild-auswahl.bmp"
innen wueste.png - 0.50 "Installation" "ThJaNDoR wird installiert" "$OUT/bild-install.bmp"
innen wueste.png - 0.50 "Installation" "ThJaNDoR wird eingespielt" "$OUT/bild-patchinstall.bmp"
innen basis.png - 0.50 "Deinstallation" "ThJaNDoR wird entfernt" "$OUT/bild-deinstall.bmp"

# Willkommen: die CD-Huelle ueber das ganze Fenster, unten links weich abgedunkelt fuer den Text (eine Schrift im
# Bild wird dort stark unscharf gemacht), Knopfleiste dunkel
convert "$SRC/willkommen.png" -resize "x${H}" -gravity center -extent "${W}x${H}" +repage "$T/w.png"
schatten 300 420 150 215 0.88 "$T/ws.png"
convert "$T/w.png" -blur 0x16 "$T/wb.png"
convert -size ${W}x${H} xc:black -fx "min(1,max(0,(335-i)/25))*min(1,max(0,(j-168)/12))" "$T/wm.png"
convert "$T/w.png" "$T/wb.png" "$T/wm.png" -composite \
  "$T/ws.png" -compose over -composite \
  \( -size ${W}x$LEISTE xc:'rgba(0,0,0,0.55)' \) -gravity northwest -geometry +0+$((H-LEISTE)) -compose over -composite \
  -type TrueColor "BMP3:$OUT/bild-willkommen.bmp"

# Fertig: Panzerszene, unten links weich abgedunkelt fuer Titel, Text und Haekchen
fuellen panzer.png 2000x1335+0+0 "$T/f.png"
schatten 300 470 100 230 0.85 "$T/fs.png"
convert "$T/f.png" "$T/fs.png" -compose over -composite \
  \( -size ${W}x$LEISTE xc:'rgba(0,0,0,0.55)' \) -gravity northwest -geometry +0+$((H-LEISTE)) -compose over -composite \
  \( "$HERE/thjandor-logo.png" -resize 64x64 \) -gravity northeast -geometry +8+8 -compose over -composite \
  -type TrueColor "BMP3:$OUT/bild-fertig.bmp"

cp "$FONT" "$OUT/thandor.ttf"
SCHRIFT="$FONT" bash "$HERE/startbild.sh" "$SRC/startbild.png" "Installieren" "$OUT/start-setup.bmp"
SCHRIFT="$FONT" bash "$HERE/startbild.sh" "$SRC/startbild.png" "Patch installieren" "$OUT/start-update.bmp"
