#!/usr/bin/env bash
# Baut das Setup und den kleinen Patch von ThJaNDoR (Open Thandor Jdnr) (NSIS, laeuft unter Linux).
#
#   tools/installer-jdnr/build.sh [BUILD_DIR] [AUSGABE_ORDNER]
#
# BUILD_DIR: Release-Bau von tools/build-linux-mingw.sh release (Standard build-linux-mingw-release; nimmt dist/).
# Braucht: makensis (apt nsis), ImageMagick (convert), x86_64-w64-mingw32-strip.
# Ergebnis: ThJaNDoR-Setup-<Stand>.exe (nur mit DATEN=..., enthaelt die Spieldaten: nicht weitergeben) und
# ThJaNDoR-Patch-<Stand>.exe
set -euo pipefail

HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd -- "$HERE/../.." && pwd)"
BUILD="${1:-$ROOT/build-linux-mingw-release}"
OUT="${2:-$BUILD/installer-jdnr}"
STAND="${STAND:-$(date +%d.%m.%Y)}"
# vierteilige Versionsnummer fuer die Dateieigenschaften: 1.0.8.MMTT
VERSION4="${VERSION4:-1.0.8.$(date +%m%d | sed 's/^0*//')}"
DIST="$BUILD/dist"
[[ -f "$DIST/thandor.exe" ]] || DIST="$BUILD"
for f in thandor.exe SDL3.dll thandor.sym; do
    [[ -f "$DIST/$f" ]] || { echo "build.sh: $DIST/$f fehlt (erst tools/build-linux-mingw.sh release)" >&2; exit 1; }
done
if grep -q 'THANDOR_DEV_TOOLS:BOOL=ON' "$BUILD/CMakeCache.txt" 2>/dev/null; then
    echo "build.sh: $BUILD ist ein Bau mit Entwicklerwerkzeugen, bitte den Release-Bau nehmen" >&2; exit 1
fi

STAGE="$OUT/stage"
rm -rf "$STAGE"
mkdir -p "$STAGE/mods" "$STAGE/ki-plaetze" "$STAGE/OpenThandorJdnr" "$STAGE/setup"

cp "$DIST/thandor.exe" "$DIST/thandor.sym" "$DIST/SDL3.dll" "$STAGE/"
x86_64-w64-mingw32-strip --strip-debug "$STAGE/SDL3.dll" "$STAGE/thandor.exe" 2>/dev/null || true
cp "$ROOT/jdnr/Jdnr-Erklaerungen.txt" "$ROOT/jdnr/SPRACHE-Diplomatie.txt" "$ROOT/jdnr/ki.ini" "$ROOT/jdnr/ki-werte.ini" \
   "$ROOT/jdnr/Thandor-Kampfrechner.html" "$STAGE/"
cp "$ROOT/jdnr/mods/"*.ini "$STAGE/mods/"
# FILME=<Ordner mit movie1000.flm bis movie1055.flm>: die gesprochenen Meldungen der Mod Diplomatie. Sie sind aus
# Bildern des Originalspiels gemacht: nicht ins Repo und nicht in den Patch fuer GitHub.
if [[ -n "${FILME:-}" ]]; then
    mkdir -p "$STAGE/mods/diplomatie"
    cp "$FILME"/movie1*.flm "$STAGE/mods/diplomatie/"
fi
cp "$ROOT/jdnr/ki-plaetze/"*.txt "$STAGE/ki-plaetze/"
# Windows-Zeilenenden fuer Notepad
sed 's/\r*$/\r/' "$HERE/LIESMICH-Jdnr.txt" > "$STAGE/LIESMICH-Jdnr.txt"

cp "$ROOT/LICENSE" "$STAGE/OpenThandorJdnr/LICENSE-OpenThandor.txt"
cp "$ROOT/third_party/miniz/LICENSE" "$STAGE/OpenThandorJdnr/LICENSE-miniz.txt"
SDL_LICENSE="$(find "$ROOT/.cross-deps" -path '*x86_64-w64-mingw32/share/licenses/SDL3/LICENSE.txt' 2>/dev/null | head -n1 || true)"
[[ -n "$SDL_LICENSE" ]] && cp "$SDL_LICENSE" "$STAGE/OpenThandorJdnr/LICENSE-SDL3.txt"
COMMIT="$(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null || echo unbekannt)"
EXE_SHA="$(sha256sum "$STAGE/thandor.exe" | cut -c1-16)"
printf 'Open Thandor Jdnr, Stand %s\r\nQuelltext: jandrenator/open-thandor, Commit %s\r\nthandor.exe sha256 %s...\r\n' \
    "$STAND" "$COMMIT" "$EXE_SHA" > "$STAGE/OpenThandorJdnr/stand.txt"

# Bilder: das grosse Bild (Willkommen/Fertig) und das Kopfbild, aus den Bildern des 1.0.8-Patch-Installers
IMG="$ROOT/tools/installer/images"
cp "$ROOT/src/platform/bootstrap/thandor.ico" "$STAGE/setup/thandor.ico"
cp "$HERE/thjandor.ico" "$STAGE/setup/thjandor.ico"
convert "$IMG/wizard-image-164x314.bmp" -type TrueColor "BMP3:$STAGE/setup/bild-gross.bmp"
convert -size 150x57 xc:black \( "$HERE/thjandor-logo.png" -resize 53x53 \) -gravity east -geometry +2+0 -composite \
    -gravity west -fill '#d8b45a' -font DejaVu-Sans-Bold -pointsize 14 -annotate +6-7 'ThJaNDoR' \
    -fill '#c0c0c0' -font DejaVu-Sans -pointsize 10 -annotate +7+11 'Open Thandor Jdnr' \
    -background black -alpha remove -type TrueColor "BMP3:$STAGE/setup/bild-kopf.bmp"

# Setup nur mit DATEN=<Ordner mit den Spieldaten> (PCKs, thandor.dat, flm\ ...); ohne nur der Patch.
# Programmdateien im Datenordner werden nicht mitgenommen.
varianten=(update)
[[ "${NUR_PATCH:-}" == 1 ]] && DATEN=""
if [[ -n "${DATEN:-}" ]]; then
    [[ -f "$DATEN/DATEN.PCK" || -f "$DATEN/daten.pck" ]] || { echo "build.sh: $DATEN ohne DATEN.PCK" >&2; exit 1; }
    DSTAGE="$OUT/daten-stage"
    rm -rf "$DSTAGE"; mkdir -p "$DSTAGE"
    # harte Links, wo moeglich (kein zweites GB auf der Platte)
    (cd "$DATEN" && find . -type f \( -iname '*.pck' -o -iname 'thandor.dat' -o -iname 'liesmich.txt' -o -iname '*.url' -o -ipath './flm/*' \) -print0 |
        while IFS= read -r -d '' f; do mkdir -p "$DSTAGE/$(dirname "$f")"; ln "$f" "$DSTAGE/$f" 2>/dev/null || cp "$f" "$DSTAGE/$f"; done)
    varianten=(setup update)
fi
# SETUPBILDER=<Ordner mit Vorlagen, siehe setupbilder.sh>: Thandor-Stil (dunkle Seiten, Thandor-Schrift, Bilder aus
# dem Spiel, Startfenster wie der Autostart der CD). Die Vorlagen sind Grafik des Originalspiels: nicht ins Repo.
stil=()
if [[ -n "${SETUPBILDER:-}" ]]; then
    bash "$HERE/setupbilder.sh" "$SETUPBILDER" "$STAGE/setup/stil"
    mv "$STAGE/setup/stil/start-setup.bmp" "$STAGE/setup/stil/start-update.bmp" "$STAGE/setup/"
    stil=(-DSTIL)
# STARTBILD=<Titelbild der CD als PNG>: nur das Startfenster wie der Autostart der Original-CD
elif [[ -n "${STARTBILD:-}" ]]; then
    bash "$HERE/startbild.sh" "$STARTBILD" "Installieren" "$STAGE/setup/start-setup.bmp"
    bash "$HERE/startbild.sh" "$STARTBILD" "Patch installieren" "$STAGE/setup/start-update.bmp"
fi
# ZIPs zum Einspielen von Hand: alle Mods (mit den Computergegnern) und nur die Computergegner
ZIPS="$OUT/zips"; rm -rf "$ZIPS" "$OUT"/ThJaNDoR-Mods-*.zip "$OUT"/ThJaNDoR-KI-Gegner-*.zip; mkdir -p "$ZIPS/mods-zip/mods" "$ZIPS/ki-zip"
sed "s/@STAND@/$STAND/; s/\r*$/\r/" "$HERE/LIESMICH-Mods.txt" > "$ZIPS/mods-zip/LIESMICH-Mods.txt"
sed "s/@STAND@/$STAND/; s/\r*$/\r/" "$HERE/LIESMICH-KI-Gegner.txt" > "$ZIPS/ki-zip/LIESMICH-KI-Gegner.txt"
for z in mods-zip ki-zip; do
    cp -r "$STAGE/ki-plaetze" "$STAGE/ki.ini" "$STAGE/ki-werte.ini" "$STAGE/Jdnr-Erklaerungen.txt" "$STAGE/SPRACHE-Diplomatie.txt" "$ZIPS/$z/"
done
cp "$STAGE/mods/"*.ini "$ZIPS/mods-zip/mods/"
(cd "$ZIPS/mods-zip" && zip -q -X -r "$OUT/ThJaNDoR-Mods-$STAND.zip" .)
(cd "$ZIPS/ki-zip" && zip -q -X -r "$OUT/ThJaNDoR-KI-Gegner-$STAND.zip" .)


for variante in "${varianten[@]}"; do
    defs=(-DSTAGE="$STAGE" -DOUTDIR="$OUT" -DSTAND="$STAND" -DVERSION4="$VERSION4" "${stil[@]}")
    [[ -f "$STAGE/setup/start-$variante.bmp" ]] && defs+=(-DSTARTBMP="$STAGE/setup/start-$variante.bmp")
    if [[ "$variante" == update ]]; then defs+=(-DUPDATE); else defs+=(-DDATEN="$DSTAGE"); fi
    [[ -d "$STAGE/mods/diplomatie" ]] && defs+=(-DFILME)
    makensis -V2 "${defs[@]}" "$HERE/open-thandor-jdnr.nsi"
done
ls -la "$OUT"/*.exe "$OUT"/*.zip
