#!/usr/bin/env python3
"""Thandor-Schrift als TrueType fuer das Setup.

    make_font.py <font.gfx> <ausgabe.ttf> [Name] [--pixel]

Standard: die hochaufgeloeste Spielschrift (wie im Spiel mit "Hochaufgeloeste Schrift", 3-fach aus
src/assets/text/hd_font_data.cpp) wird mit potrace zu glatten Umrissen; Abstaende, Grundlinie und Zeichen (cp1252)
wie in engine\\font.gfx (aus ENGINE.PCK). --pixel: jeder Pixel der 1x-Schrift ein Quadrat (scharf bei 15 px).
Braucht fontforge mit Python (apt python3-fontforge; laeuft mit dem Python, fuer das es gebaut ist), potrace, Pillow.
Die Schrift stammt aus dem Originalspiel: nicht ins Repo, nur fuer den eigenen Gebrauch.
"""
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'data'))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'data', 'font_hd'))
import gfx  # noqa: E402
import numpy as np  # noqa: E402
import fontforge  # noqa: E402
from PIL import Image  # noqa: E402
from upscale import alpha_of  # noqa: E402

args = [a for a in sys.argv[1:] if not a.startswith('--')]
PIXEL = '--pixel' in sys.argv
fn, out = args[0], args[1]
name = args[2] if len(args) > 2 else 'Thandor'
d, imgs = gfx.read(fn)
U = 64
H = imgs[65].size[1]
a = alpha_of(d, imgs[65])
rows = np.where(a.max(axis=1) >= 0.4)[0]
base = int(rows[-1]) + 1  # Zeilen ueber der Grundlinie


def hd_glyphs(scale=3):
    """Alpha (0..255) der hochaufgeloesten Glyphen von font.gfx, Index = Zeichencode."""
    src = open(os.path.join(ROOT, 'src', 'assets', 'text', 'hd_font_data.cpp')).read()
    packed = bytes(int(x, 16) for x in re.findall(r'0x([0-9A-F]{2})', src[src.index('g_HdFontPacked[] = {'):]))
    raw = zlib.decompress(packed)
    assert raw[:4] == b'OTHF'
    sets, o = [], 12
    for _ in range(struct.unpack('<I', raw[8:12])[0]):
        f, sc, c = raw[o], raw[o + 1], struct.unpack('<H', raw[o + 2:o + 4])[0]
        recs = [struct.unpack('<IHH', raw[o + 4 + i * 8:o + 12 + i * 8]) for i in range(c)]
        sets.append((f, sc, recs))
        o += 4 + c * 8
    for f, sc, recs in sets:
        glyphs = []
        for _, w, h in recs:
            n = w * h * sc * sc
            glyphs.append(np.frombuffer(raw[o:o + n], np.uint8).reshape(h * sc, w * sc))
            o += n
        if f == 0 and sc == scale:
            return glyphs
    raise SystemExit('keine HD-Glyphen')


def trace(alpha, tmp, up=4):
    """Umrisse (Liste von Punktlisten, Pixel der hochgerechneten Glyphe, y nach oben) ueber potrace."""
    im = Image.fromarray(alpha).resize((alpha.shape[1] * up, alpha.shape[0] * up), Image.BICUBIC)
    bw = im.point(lambda v: 0 if v >= 128 else 255).convert('1')
    pbm = os.path.join(tmp, 'g.pbm')
    bw.save(pbm)
    gj = subprocess.run(['potrace', '-b', 'geojson', '-a', '1.0', '-O', '0.4', '-t', '2', '-o', '-', pbm],
                        check=True, capture_output=True, text=True).stdout
    polys = []
    for feat in json.loads(gj).get('features', []):
        geom = feat['geometry']
        rings = geom['coordinates'] if geom['type'] == 'Polygon' else [r for p in geom['coordinates'] for r in p]
        polys.extend(rings)
    return polys, im.size[1]


f = fontforge.font()
f.fontname = name.replace(' ', '')
f.familyname = name
f.fullname = name
f.encoding = 'UnicodeFull'
f.em = H * U
f.ascent = base * U
f.descent = (H - base) * U
f.copyright = 'Glyphs from the game font of Thandor - Die Invasion (engine\\font.gfx); private use'
hd = None if PIXEL else hd_glyphs(3)
tmp = tempfile.mkdtemp()
for c in range(32, 256):
    try:
        uni = ord(bytes([c]).decode('cp1252'))
    except UnicodeDecodeError:
        continue
    im = imgs[c]
    w, h = im.size
    g = f.createChar(uni)
    pen = g.glyphPen()
    if w and h and PIXEL:
        al = alpha_of(d, im)
        for y in range(h):
            x = 0
            while x < w:
                if al[y, x] >= 0.4:
                    x0 = x
                    while x < w and al[y, x] >= 0.4:
                        x += 1
                    top = (base - y) * U
                    bot = top - U
                    pen.moveTo((x0 * U, bot))
                    pen.lineTo((x0 * U, top))
                    pen.lineTo((x * U, top))
                    pen.lineTo((x * U, bot))
                    pen.closePath()
                else:
                    x += 1
    elif w and h and hd[c].max() >= 128:
        polys, ph = trace(hd[c], tmp)
        k = U / 12.0  # 3-fach, dann 4-fach hochgerechnet: 12 Pixel je Spielpixel
        for ring in polys:
            pts = [(x * k, y * k - (h - base) * U) for x, y in ring]
            if len(pts) < 3:
                continue
            pen.moveTo(pts[0])
            for p in pts[1:]:
                if p != pts[0]:
                    pen.lineTo(p)
            pen.closePath()
    pen = None
    g.width = im.logical[0] * U
    g.removeOverlap()
    g.correctDirection()
    if not PIXEL:
        g.simplify(1.5)
        g.round()
# Zeilenhoehe = Zeichenhoehe (sonst rechnet fontforge Abstaende dazu)
for k in ('os2_winascent_add', 'os2_windescent_add', 'os2_typoascent_add', 'os2_typodescent_add',
          'hhea_ascent_add', 'hhea_descent_add'):
    setattr(f, k, False)
f.os2_winascent = f.os2_typoascent = f.hhea_ascent = base * U
f.os2_windescent = (H - base) * U
f.hhea_descent = f.os2_typodescent = -(H - base) * U
f.os2_typolinegap = f.hhea_linegap = 0
f.generate(out)
print('ok', out, 'Hoehe', H, 'Grundlinie', base, 'pixel' if PIXEL else 'glatt')
