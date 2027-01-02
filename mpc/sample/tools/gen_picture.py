#!/usr/bin/env python3
"""The 320x240 picture SampleBoot shows for Luma (its own text covers the top and bottom 46 lines).   usage: gen_picture.py <gen folder> <out.png>"""
import math, sys
from PIL import Image, ImageDraw
S = 4; im = Image.new('RGB', (320 * S, 240 * S), (11, 13, 14)); d = ImageDraw.Draw(im)
for r in range(15):
    z = r / 14; w = 300 * (.58 + .42 * z); y = 62 + 120 * z ** 1.2; k = .2 + .8 * z * z
    pts = [((160 - w / 2 + w * i / 160) * S, (y - 26 * (.5 + .5 * z) * math.exp(-((i / 160 - .5) / .2) ** 2) * (1 + .6 * math.sin(i * .35 + r * .9)) * .7) * S) for i in range(161)]
    d.polygon(pts + [(pts[-1][0], 240 * S), (pts[0][0], 240 * S)], fill=(11, 13, 14))
    c = (255, 92, 174) if r == 14 else tuple(round(11 + (v - 11) * k) for v in (134, 228, 255)); d.line(pts, fill=c, width=round((1 + z) * S * .8), joint='curve')
im.resize((320, 240), Image.LANCZOS).save(sys.argv[2])
