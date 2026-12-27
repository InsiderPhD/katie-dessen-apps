#!/usr/bin/env python3
"""Puts the first screen of every app in one picture, docs/screenshots/apps.png,
from the ones docs_shots.py and docs_shots_bookfusion.py made. Needs Pillow.

  python3 tools/gallery.py"""
import os, sys
from PIL import Image, ImageDraw, ImageFont

SHOTS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "docs/screenshots")
ROWS = [[("bookshelf", "Bookshelf"), ("licorice", "Licorice"), ("reading-now", "Reading Now")],
        [("saved", "Saved"), ("tbr", "To Be Read"), ("authors", "Authors & Series"), ("sync-list", "BookFusion")]]
W, H, GAP, LABEL, EDGE = 480, 800, 60, 70, 6

wide = max(map(len, ROWS))
page = Image.new("L", (wide * (W + GAP) + GAP, len(ROWS) * (H + LABEL + GAP) + GAP), 236)
draw = ImageDraw.Draw(page)
font = ImageFont.load_default(34)
for r, row in enumerate(ROWS):
    left = (page.width - len(row) * (W + GAP) + GAP) // 2
    for k, (name, label) in enumerate(row):
        x, y = left + k * (W + GAP), GAP + r * (H + LABEL + GAP)
        draw.rounded_rectangle((x - EDGE, y - EDGE, x + W + EDGE - 1, y + H + EDGE - 1), 14, 60)
        page.paste(Image.open(f"{SHOTS}/{name}.png").convert("L"), (x, y))
        draw.text((x + W // 2, y + H + 20), label, 30, font, "ma")
page.save(SHOTS + "/apps.png", optimize=True)
