#!/usr/bin/env python3
"""Draws the top-down layout of the Yard map from the same numbers the level is
built from, so the picture and the level cannot drift apart."""
import os
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCALE = 13.0
MARGIN = 70
WORLD = (-32.0, -30.0, 32.0, 30.0)  # x0, z0, x1, z1

# (x0, z0, x1, z1) rectangles in world metres. z grows towards the attacker.
WALLS = [
    # perimeter
    (-32, -30, 32, -29.3), (-32, 29.3, 32, 30), (-32, -30, -31.3, 30), (31.3, -30, 32, 30),
    # mid corridor walls, with the doors left open
    (-5.6, -8, -5.0, 4), (-5.6, 6.5, -5.0, 10),
    (5.0, -8, 5.6, 4), (5.0, 6.5, 5.6, 10),
    # mid north wall with the catwalk ramp gap
    (-5.6, -8.6, -2.2, -8.0), (2.2, -8.6, 5.6, -8.0),
    # A site box: open to the south
    (11.0, 0.0, 23.0, 0.7), (11.0, 0.0, 11.7, 12.0), (22.3, 0.0, 23.0, 12.0),
    # A short corridor
    (10.0, 12.0, 10.7, 18.0), (17.3, 12.0, 18.0, 18.0),
    # A connector from mid to A
    (5.6, -1.0, 11.0, -0.3), (5.6, 1.6, 11.0, 2.3),
    # B site box
    (-24.0, -20.0, -12.0, -19.3), (-24.0, -20.0, -23.3, -6.0), (-12.7, -20.0, -12.0, -6.0),
    # B long corridor
    (-24.0, 4.0, -23.3, 20.0), (-16.7, 4.0, -16.0, 20.0),
    # B tunnel from mid to B
    (-16.0, -4.7, -5.6, -4.0), (-16.0, -2.4, -5.6, -1.7),
    (-16.0, -10.0, -15.3, -2.0), (-12.7, -10.0, -12.0, -2.0),
    # spawn walls, so neither spawn looks into the middle of the map
    (-8.0, 20.0, -7.3, 25.0), (7.3, 20.0, 8.0, 25.0),
    (-8.0, 12.0, -7.3, 18.0), (7.3, 12.0, 8.0, 18.0),
    (-6.0, -26.0, -5.3, -20.0), (5.3, -26.0, 6.0, -20.0),
]

SITES = {"A": (17.0, 6.0), "B": (-18.0, -14.0)}
SPAWNS = {"T": (0.0, 26.0), "CT": (0.0, -26.0)}
CATWALK = (-6.0, -12.0, 6.0, -4.0)

ROUTES = [
    ("T to A, short", [(0, 26), (14, 22), (14, 16), (17, 12), (17, 6)], (214, 96, 60)),
    ("T to B, long", [(0, 26), (-14, 22), (-20, 18), (-20, 8), (-18, -6), (-18, -14)], (60, 110, 200)),
    ("T to mid to A", [(0, 26), (0, 10), (0, -2), (8, 0), (17, 6)], (150, 80, 180)),
    ("T to mid to B", [(0, 26), (0, 10), (0, -2), (-10, -3), (-14, -7), (-18, -14)], (60, 160, 120)),
    ("CT to A", [(0, -26), (8, -18), (17, -6), (17, 6)], (200, 170, 60)),
    ("CT to B", [(0, -26), (-9, -18), (-18, -14)], (200, 170, 60)),
]

LABELS = [
    ((0, 27.5), "T SPAWN"), ((0, -27.5), "CT SPAWN"),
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
