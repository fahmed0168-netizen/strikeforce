#!/usr/bin/env python3
"""Draws the top-down layout of the Yard map from the same numbers the level is
built from, so the picture and the level cannot drift apart."""
import os
import re
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCALE = 13.0
MARGIN = 70
WORLD = (-32.0, -30.0, 32.0, 30.0)  # x0, z0, x1, z1

# (x0, z0, x1, z1) rectangles in world metres. z grows towards the attacker.
def walls_from_source():
    """Reads the wall runs out of the level builder, so the drawing is the level."""
    source = open(os.path.join(ROOT, "Game", "MapBuilder.cpp"), encoding="utf-8").read()
    block = source[source.index("const WallRun wallRuns[] = {"):]
    block = block[:block.index("};")]
    runs = []
    for match in re.finditer(
            r"\{\s*(-?[0-9.]+)f,\s*(-?[0-9.]+)f,\s*(-?[0-9.]+)f,\s*(-?[0-9.]+)f,\s*\"",
            block):
        x0, z0, x1, z1 = (float(value) for value in match.groups())
        runs.append((x0, z0, x1, z1))
    return runs


WALLS = walls_from_source()

SITES = {"A": (17.0, 5.0), "B": (-18.0, -14.0)}
SPAWNS = {"T": (0.0, 26.0), "CT": (0.0, -26.0)}
CATWALK = (-6.0, -12.0, 6.0, -6.0)

ROUTES = [
    ("T to A, short", [(0, 26), (11, 24), (14, 20), (14.3, 16), (14.5, 12), (16, 8), (17, 5)],
     (214, 96, 60)),
    ("T to B, long", [(0, 26), (-13, 24), (-18, 20), (-20, 16), (-20, 6), (-20, -3), (-18, -9),
                      (-18, -14)], (60, 110, 200)),
    ("T to mid to A", [(0, 26), (11, 24), (14, 20), (10, 15), (2, 13), (0, 9), (0, 0), (7, 0),
                       (12, 2), (17, 5)], (150, 80, 180)),
    ("T to mid to B", [(0, 26), (11, 24), (14, 20), (10, 15), (2, 13), (0, 9), (0, 0), (-10.1, 0),
                       (-10.1, -3), (-10.1, -14), (-13, -14), (-18, -14)],
     (60, 160, 120)),
    ("CT to A", [(0, -26), (11, -24.5), (17.6, -9), (17.6, -2), (17.6, 2), (17, 5)],
     (200, 170, 60)),
    ("CT to B", [(0, -26), (10.7, -24.5), (10.7, -21.4), (-17.6, -21.3), (-17.6, -18), (-18, -14)], (200, 170, 60)),
]

LABELS = [
    ((0, 27.5), "T SPAWN"), ((0, -27.5), "CT SPAWN"), ((1, -21.5), "RETURNS"),
    ((17, 4.0), "A SITE"), ((-18, -16.0), "B SITE"),
    ((0, 7.0), "MID"), ((0, -2.0), "MID CROSS"), ((0, -8.5), "CATWALK"),
    ((14, 20.0), "A SHORT"), ((-20, 14.0), "B LONG"), ((-10, -6.0), "B TUNNEL"),
    ((8, 1.0), "A CONNECTOR"), ((0, 11.5), "MID DOORS"),
]


def to_pixels(x, z):
    return (MARGIN + (x - WORLD[0]) * SCALE, MARGIN + (z - WORLD[1]) * SCALE)


def main():
    width = int((WORLD[2] - WORLD[0]) * SCALE) + MARGIN * 2
    height = int((WORLD[3] - WORLD[1]) * SCALE) + MARGIN * 2
    image = Image.new("RGB", (width, height), (24, 26, 30))
    draw = ImageDraw.Draw(image)
    try:
        font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 15)
        small = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 12)
    except OSError:
        font = ImageFont.load_default()
        small = font

    # floor
    draw.rectangle([to_pixels(WORLD[0], WORLD[1]), to_pixels(WORLD[2], WORLD[3])],
                   fill=(44, 46, 52), outline=(90, 92, 100), width=2)

    # catwalk hatch
    x0, z0 = to_pixels(CATWALK[0], CATWALK[1])
    x1, z1 = to_pixels(CATWALK[2], CATWALK[3])
    draw.rectangle([x0, z0, x1, z1], fill=(70, 74, 84), outline=(130, 134, 146), width=1)
    for offset in range(int(z0), int(z1), 8):
        draw.line([(x0, offset), (x1, offset + 8)], fill=(96, 100, 112), width=1)

    draw.rectangle([to_pixels(2.65, -6), to_pixels(4.95, -1.5)], fill=(92, 102, 114))

    # walls
    for rect in WALLS:
        draw.rectangle([to_pixels(rect[0], rect[1]), to_pixels(rect[2], rect[3])],
                       fill=(150, 150, 158))

    # routes
    for name, points, colour in ROUTES:
        pixels = [to_pixels(x, z) for x, z in points]
        draw.line(pixels, fill=colour, width=3, joint="curve")
        for point in pixels:
            draw.ellipse([point[0] - 2, point[1] - 2, point[0] + 2, point[1] + 2], fill=colour)

    # sites and spawns
    for name, (x, z) in SITES.items():
        px, pz = to_pixels(x, z)
        draw.ellipse([px - 20, pz - 20, px + 20, pz + 20], outline=(232, 92, 84), width=3)
        draw.text((px - 6, pz - 8), name, fill=(255, 255, 255), font=font)
    for name, (x, z) in SPAWNS.items():
        px, pz = to_pixels(x, z)
        draw.rectangle([px - 12, pz - 12, px + 12, pz + 12], outline=(120, 200, 255), width=3)

    for (x, z), text in LABELS:
        px, pz = to_pixels(x, z)
        draw.text((px + 6, pz - 6), text, fill=(214, 216, 222), font=small)

    # legend
    legend_y = height - MARGIN + 18
    draw.text((MARGIN, legend_y - 14), "Routes", fill=(214, 216, 222), font=font)
    offset = MARGIN + 90
    for name, _, colour in ROUTES:
        draw.line([(offset, legend_y - 6), (offset + 26, legend_y - 6)], fill=colour, width=3)
        draw.text((offset + 32, legend_y - 13), name, fill=(200, 202, 208), font=small)
        offset += 32 + int(draw.textlength(name, font=small)) + 18

    out = os.path.join(ROOT, "Docs", "map-yard.png")
    image.save(out)
    print("wrote", out, image.size)


if __name__ == "__main__":
    main()
