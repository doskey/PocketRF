#!/usr/bin/env python3
# Draws docs/images/logo.png (README header): the launcher icon of
# packaging/draw_icon.py at 2x, then "PocketRF" in DejaVu Sans Bold.
#   python3 docs/draw_logo.py docs/images/logo.png
import sys
from PIL import Image, ImageDraw, ImageFont

S = 8
ORANGE = (255, 130, 0, 255)
W = (255, 255, 255, 255)


def icon(n):
    k = n / 90 * S          # same geometry as the 90 px icon
    im = Image.new("RGBA", (round(90 * k),) * 2, (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    m = 3 * k
    d.rounded_rectangle([m, m, 87 * k - 1, 87 * k - 1], radius=18 * k, fill=ORANGE)
    cx, cy = 45 * k, 39 * k
    r = 6 * k
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=W)
    d.polygon([(cx - 3 * k, cy + 4 * k), (cx + 3 * k, cy + 4 * k), (cx + 11 * k, cy + 30 * k), (cx - 11 * k, cy + 30 * k)], fill=W)
    d.polygon([(cx - 2 * k, cy + 10 * k), (cx + 2 * k, cy + 10 * k), (cx + 7 * k, cy + 26 * k), (cx - 7 * k, cy + 26 * k)], fill=ORANGE)
    for rad in (15 * k, 26 * k):
        box = [cx - rad, cy - rad, cx + rad, cy + rad]
        d.arc(box, start=-40, end=40, fill=W, width=round(5 * k))
        d.arc(box, start=140, end=220, fill=W, width=round(5 * k))
    return im.resize((n, n), Image.LANCZOS)


H, PAD, GAP, ICON = 200, 36, 28, 128
font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 96)
text = "PocketRF"
x0, y0, x1, y1 = font.getbbox(text)
width = PAD + ICON + GAP + (x1 - x0) + PAD
out = Image.new("RGBA", (width, H), (0, 0, 0, 0))
d = ImageDraw.Draw(out)
d.rounded_rectangle([0, 0, width - 1, H - 1], radius=24, fill=(255, 255, 255, 255))
out.alpha_composite(icon(ICON), (PAD, (H - ICON) // 2))
tx = PAD + ICON + GAP - x0
ty = (H - (y1 - y0)) // 2 - y0
d.text((tx, ty), "Pocket", font=font, fill=(34, 34, 34, 255))
d.text((tx + font.getlength("Pocket"), ty), "RF", font=font, fill=ORANGE)
out.save(sys.argv[1], optimize=True)
