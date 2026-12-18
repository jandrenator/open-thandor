#!/usr/bin/env bash
# Startbild im Stil des Autostart-Fensters der Original-CD: Titelbild (799x609, aus dem Autostart der CD) mit
# eigenen Knoepfen an den Stellen der alten. Das Titelbild selbst liegt nicht im Repo (Grafik des Originalspiels).
#   startbild.sh QUELLE.png "Beschriftung Knopf 1" AUSGABE.bmp
# SCHRIFT=<thandor.ttf>: Beschriftung in der Thandor-Schrift (gold, pixelscharf), sonst DejaVu Sans
set -euo pipefail
SRC="$1"; LABEL="$2"; OUT="$3"
W=497; H=361   # Innenraum des Setup-Fensters bei 100 % (Modern UI)
TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
B="rgba(125,125,130,0.42)"; R="rgba(220,220,225,0.35)"
convert "$SRC" -resize '799x609!' -crop 799x580+0+29 +repage \
  -region 176x34+94+10 -blur 0x10 -region 176x33+94+67 -blur 0x10 -region 176x33+289+67 -blur 0x10 \
  -region 176x35+289+125 -blur 0x10 +region \
  -fill "$B" -stroke "$R" -strokewidth 1 \
  -draw "rectangle 95,11 270,43" -draw "rectangle 95,68 270,99" -draw "rectangle 290,68 465,99" \
  -draw "rectangle 290,126 465,159" -resize "${W}x${H}!" "$TMP/bild.png"
if [[ -n "${SCHRIFT:-}" ]]; then TEXT=(+antialias -fill '#e8d8a8' -font "$SCHRIFT" -pointsize 15)
else TEXT=(-fill white -font DejaVu-Sans -pointsize 10.5); fi
knopf() { # x1 y1 x2 y2 text (Bildkoordinaten 799x580)
  local x1=$(( $1 * W / 799 )) y1=$(( $2 * H / 580 )) x2=$(( $3 * W / 799 )) y2=$(( $4 * H / 580 ))
  convert "$TMP/bild.png" \( -size $((x2-x1))x$((y2-y1)) xc:none "${TEXT[@]}" \
    -gravity center -annotate +0+0 "$5" \) -gravity northwest -geometry +${x1}+${y1} -composite "$TMP/bild.png"
}
knopf 95 11 270 43 "$LABEL"
knopf 95 68 270 99 "LIESMICH"
knopf 290 68 465 99 "Im Netz"
knopf 290 126 465 159 "Beenden"
convert "$TMP/bild.png" -type TrueColor "BMP3:$OUT"
