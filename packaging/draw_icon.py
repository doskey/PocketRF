#!/usr/bin/env python3
# Draws packaging/deb/images/pocketrf.png (90x90 APPLaunch icon):
#   python3 packaging/draw_icon.py packaging/deb/images/pocketrf.png [preview.png]
import sys
from PIL import Image, ImageDraw
S = 8                     # supersampling
N = 90                    # APPLaunch icon size
im = Image.new("RGBA", (N * S, N * S), (0, 0, 0, 0))
d = ImageDraw.Draw(im)
m = 3                     # equal margin on all sides
d.rounded_rectangle([m * S, m * S, (N - m) * S - 1, (N - m) * S - 1], radius=18 * S, fill=(255, 130, 0, 255))
W = (255, 255, 255, 255)
cx, cy = 45 * S, 39 * S
r = 6 * S
d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=W)
# mast: tapered triangle from the dot down to a base line
d.polygon([(cx - 3 * S, cy + 4 * S), (cx + 3 * S, cy + 4 * S), (cx + 11 * S, cy + 30 * S), (cx - 11 * S, cy + 30 * S)], fill=W)
d.polygon([(cx - 2 * S, cy + 10 * S), (cx + 2 * S, cy + 10 * S), (cx + 7 * S, cy + 26 * S), (cx - 7 * S, cy + 26 * S)], fill=(255, 130, 0, 255))
# waves, symmetric left and right of the dot
w = 5 * S
for rad in (15 * S, 26 * S):
    box = [cx - rad, cy - rad, cx + rad, cy + rad]
    d.arc(box, start=-40, end=40, fill=W, width=w)
    d.arc(box, start=140, end=220, fill=W, width=w)
out = im.resize((N, N), Image.BOX)
out.save(sys.argv[1], optimize=True)
if len(sys.argv) > 2:
    out.resize((360, 360), Image.NEAREST).save(sys.argv[2])

