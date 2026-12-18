#!/usr/bin/env python3
"""Thandor-Schrift als TrueType fuer das Setup, aus der Spielschrift engine\\font.gfx (in ENGINE.PCK).

    make_font.py <font.gfx> <ausgabe.ttf> [Name]

Jeder Pixel der Spielschrift wird ein Quadrat (64 Einheiten), Zeichen = cp1252-Code wie im Spiel.
Scharf bei 15 Pixel Zeichenhoehe (CreateFont-Hoehe -15) und ganzen Vielfachen davon.
Braucht fontforge mit Python (apt python3-fontforge; laeuft mit dem Python, fuer das es gebaut ist).
Die Schrift stammt aus dem Originalspiel: nicht ins Repo, nur fuer den eigenen Gebrauch.
"""
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'data'))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'data', 'font_hd'))
import gfx  # noqa: E402
import numpy as np  # noqa: E402
import fontforge  # noqa: E402
from upscale import alpha_of  # noqa: E402

fn, out = sys.argv[1], sys.argv[2]
name = sys.argv[3] if len(sys.argv) > 3 else 'Thandor'
d, imgs = gfx.read(fn)
U = 64
H = imgs[65].size[1]
a = alpha_of(d, imgs[65])
rows = np.where(a.max(axis=1) >= 0.4)[0]
base = int(rows[-1]) + 1  # Zeilen ueber der Grundlinie
f = fontforge.font()
f.fontname = name.replace(' ', '')
f.familyname = name
f.fullname = name
f.encoding = 'UnicodeFull'
f.em = H * U
f.ascent = base * U
f.descent = (H - base) * U
f.copyright = 'Glyphs from the game font of Thandor - Die Invasion (engine\\font.gfx); private use'
for c in range(32, 256):
    try:
        uni = ord(bytes([c]).decode('cp1252'))
    except UnicodeDecodeError:
        continue
    im = imgs[c]
    w, h = im.size
    g = f.createChar(uni)
    pen = g.glyphPen()
    if w and h:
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
    pen = None
    g.width = im.logical[0] * U
    g.removeOverlap()
    g.correctDirection()
# Zeilenhoehe = Zeichenhoehe (sonst rechnet fontforge Abstaende dazu)
for k in ('os2_winascent_add', 'os2_windescent_add', 'os2_typoascent_add', 'os2_typodescent_add',
          'hhea_ascent_add', 'hhea_descent_add'):
    setattr(f, k, False)
f.os2_winascent = f.os2_typoascent = f.hhea_ascent = base * U
f.os2_windescent = (H - base) * U
f.hhea_descent = f.os2_typodescent = -(H - base) * U
f.os2_typolinegap = f.hhea_linegap = 0
f.generate(out)
print('ok', out, 'Hoehe', H, 'Grundlinie', base)
