#!/usr/bin/env python3
"""The launcher's two 70x70 tiles. usage: gen_tiles.py <web folder> <out dir>     needs Pillow, fonttools and brotli"""
import io, math, os, sys
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont
web, out = sys.argv[1:3]; k = 8
def font(n): b = io.BytesIO(); t = TTFont(os.path.join(web, 'unbounded-700.woff2')); t.flavor = None; t.save(b); b.seek(0); return ImageFont.truetype(b, n * k)
def tile(bg): im = Image.new('RGBA', (70 * k, 70 * k)); d = ImageDraw.Draw(im); d.rounded_rectangle((3 * k, 3 * k, 67 * k, 67 * k), 14 * k, fill=bg); return im, d
im, d = tile('#070808')                                   # Luma's ridges, with the nearest one pink
for i in range(7):
    z = i / 6; s = .6 + .4 * z; y = (18 + 26 * z ** 1.2) * k; w = 54 * s * k; x = (70 * k - w) / 2; c = (255, 92, 174) if i == 6 else tuple(round(7 + (v - 7) * (.3 + .7 * z)) for v in (134, 228, 255))
    p = [(x + w * j / 60, y - math.exp(-((j / 60 - .5 - .16 * math.sin(i * 1.3)) / .17) ** 2) * 15 * s * k) for j in range(61)]; d.polygon(p + [(x + w, y + 6 * k), (x, y + 6 * k)], fill='#070808'); d.line(p, fill=c, width=round((1 + 1.1 * z) * k), joint='curve')
d.text((35 * k, 56 * k), 'LUMA', font=font(11), fill='#eff1ee', anchor='mm'); im.resize((70, 70), Image.LANCZOS).save(f'{out}/idle.png')
im, d = tile('#ff5cae'); d.text((35 * k, 25 * k), 'SAVE', font=font(15), fill='#2b0418', anchor='mm'); d.text((35 * k, 46 * k), 'FIRST', font=font(14), fill='#2b0418', anchor='mm'); im.resize((70, 70), Image.LANCZOS).save(f'{out}/armed.png')
