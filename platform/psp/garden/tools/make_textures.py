#!/usr/bin/env python3
"""Draws every texture of the garden. Needs numpy and Pillow.

All of them have at most 256 colors, which the PSP stores with one byte per pixel, and sides
that are powers of two, which it can repeat.
"""

from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

OUT = Path(__file__).resolve().parents[1] / "textures"
rng = np.random.default_rng(7)


def noise(w, h, cells, octaves=4, seed=0):
    """Tileable value noise, 0..1. cells: features per tile, or a pair of them."""
    r = np.random.default_rng(seed)
    cx, cy = cells if isinstance(cells, tuple) else (cells, cells)
    total = np.zeros((h, w))
    amplitude, weight = 1.0, 0.0
    for _ in range(octaves):
        grid = r.random((cy, cx))
        x, y = np.arange(w) / w * cx, np.arange(h) / h * cy
        xi, yi = x.astype(int), y.astype(int)
        fx, fy = x - xi, y - yi
        fx, fy = fx * fx * (3 - 2 * fx), (fy * fy * (3 - 2 * fy))[:, None]
        a = grid[np.ix_(yi % cy, xi % cx)] * (1 - fx) + grid[np.ix_(yi % cy, (xi + 1) % cx)] * fx
        b = grid[np.ix_((yi + 1) % cy, xi % cx)] * (1 - fx) + grid[np.ix_((yi + 1) % cy, (xi + 1) % cx)] * fx
        total += (a * (1 - fy) + b * fy) * amplitude
        weight += amplitude
        amplitude *= 0.5
        cx, cy = min(cx * 2, w), min(cy * 2, h)
    return total / weight


def ramp(t, *stops):
    """Colors from (position, (r, g, b[, a])) stops."""
    t = np.clip(t, 0, 1)
    pos = [s[0] for s in stops]
    return np.stack([np.interp(t, pos, [s[1][i] for s in stops]) for i in range(len(stops[0][1]))], axis=-1)


def grid(w, h):
    return np.meshgrid((np.arange(w) + 0.5) / w, (np.arange(h) + 0.5) / h)


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def over(base, color, alpha):
    return base * (1 - alpha[..., None]) + np.asarray(color, float) * alpha[..., None]


def save(name, data, colors=256, dither=True):
    image = Image.fromarray(np.clip(data, 0, 255).astype(np.uint8))
    if image.getcolors(256):
        image.save(OUT / f"{name}.png", optimize=True)
        return
    if image.mode == "RGBA":
        image = image.quantize(colors, method=Image.Quantize.FASTOCTREE).convert("RGBA")
    else:
        palette = image.quantize(colors, method=Image.Quantize.MEDIANCUT)
        image = image.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG if dither else 0).convert("RGB")
    image.save(OUT / f"{name}.png", optimize=True)


def clouds(w, h, sky, amount, seed, tint=(255, 255, 255), height=0.62):
    """Big, soft, glossy clouds near the horizon."""
    x, y = grid(w, h)
    r = np.random.default_rng(seed)
    cover = np.zeros((h, w))
    shade = np.zeros((h, w))
    for _ in range(amount):
        cx, cy, size = r.random(), r.normal(height, 0.07), r.uniform(0.05, 0.11)
        for _ in range(34):
            px, py = cx + r.normal(0, size * 1.0), cy - abs(r.normal(0, size * 0.55))
            rad = size * r.uniform(0.35, 1.0)
            dx = np.abs(x - px)
            dx = np.minimum(dx, 1 - dx) * 2.0
            d = np.sqrt(dx**2 + (y - py) ** 2) / rad
            puff = 1 - smooth(0.2, 1.0, d)
            lit = np.clip(0.75 - (y - py) / rad * 0.45, 0, 1)
            shade = np.where(puff > cover, shade * (1 - puff) + lit * puff, shade)
            cover = np.maximum(cover, puff)
        cover *= np.where(y > cy + size * 0.2, 1 - smooth(cy + size * 0.2, cy + size * 0.55, y), 1)
    lit = ramp(shade, (0, (150, 200, 235)), (0.6, (225, 243, 255)), (1, (255, 255, 255))) * np.asarray(tint) / 255.0
    a = (cover * 0.95)[..., None]
    return sky * (1 - a) + lit * a


def bokeh(image, amount, seed, colors, ymin=0.05, ymax=0.8, size=(0.01, 0.05)):
    h, w, _ = image.shape
    x, y = grid(w, h)
    r = np.random.default_rng(seed)
    for _ in range(amount):
        rad = r.uniform(*size)
        dx = np.abs(x - r.random())
        d = np.sqrt((np.minimum(dx, 1 - dx) * w / h) ** 2 + (y - r.uniform(ymin, ymax)) ** 2) / rad
        ring = (1 - smooth(0.85, 1.0, d)) * (0.10 + 0.30 * smooth(0.6, 0.95, d))
        image = over(image, colors[r.integers(len(colors))], ring)
    return image


def skies():
    w, h = 512, 256
    x, y = grid(w, h)
    # The lower half is seen near the horizon, y = 1 is just below it.
    day = ramp(y, (0, (20, 105, 200)), (0.45, (70, 175, 240)), (0.8, (165, 228, 252)), (1, (232, 250, 250)))
    d = np.sqrt(((x - 0.3) * 2) ** 2 + (y - 0.25) ** 2)
    day = over(day, (255, 255, 245), np.exp(-((d / 0.09) ** 2)) + 0.35 * np.exp(-((d / 0.3) ** 2)))
    day = clouds(w, h, day, 9, 3)
    # Light streaks and bubbles, the trademarks of the style.
    for k in range(4):
        wave = 0.42 + 0.05 * k + 0.06 * np.sin(2 * np.pi * (x * (1 + k % 2) + k * 0.21))
        day = over(day, (255, 255, 255), 0.22 * np.exp(-(((y - wave) / 0.012) ** 2)))
    save("sky_meadow", bokeh(day, 34, 5, [(255, 255, 255), (200, 255, 220), (190, 240, 255)]))

    park = ramp(y, (0, (0, 120, 215)), (0.5, (60, 200, 245)), (0.85, (190, 245, 255)), (1, (250, 255, 235)))
    d = np.sqrt(((x - 0.68) * 2) ** 2 + (y - 0.2) ** 2)
    angle = np.arctan2(y - 0.2, (x - 0.68) * 2)
    park = over(park, (255, 252, 215), np.clip(np.exp(-((d / 0.08) ** 2)) + (0.16 + 0.12 * np.cos(angle * 14)) * np.exp(-d / 0.35), 0, 1))
    save("sky_park", clouds(w, h, park, 6, 21, (255, 253, 248), 0.72))

    night = ramp(y, (0, (6, 10, 44)), (0.5, (22, 30, 92)), (0.85, (60, 58, 140)), (1, (120, 90, 170)))
    stars = rng.random((h, w))
    night = over(night, (255, 255, 255), np.where(stars > 0.9965, 0.9, np.where(stars > 0.99, 0.35, 0)) * (1 - smooth(0.6, 0.95, y)))
    for k, color in enumerate([(70, 255, 190), (90, 200, 255), (200, 120, 255)]):
        base = 0.46 + 0.07 * k + 0.09 * np.sin(2 * np.pi * (x * (k + 1) + k * 0.3)) + 0.03 * np.sin(2 * np.pi * (x * 5 + k))
        streaks = 0.55 + 0.45 * noise(w, h, (48, 1), 2, 40 + k)
        up = np.where(y < base, np.exp(-(base - y) / 0.17), np.exp(-(((y - base) / 0.02) ** 2)))
        night = over(night, color, 0.62 * up * streaks)
    d = np.sqrt(((x - 0.8) * 2) ** 2 + (y - 0.2) ** 2)
    night = over(night, (255, 250, 225), np.clip((1 - smooth(0.05, 0.058, d)) * 0.95 + 0.3 * np.exp(-d / 0.09), 0, 1))
    save("sky_night", bokeh(night, 20, 9, [(150, 220, 255), (220, 170, 255), (140, 255, 210)]))


def grounds():
    n = 128
    x, y = grid(n, n)
    blades = noise(n, n, (32, 10), 3, 1) * 0.6 + noise(n, n, 5, 4, 2) * 0.4
    grass = ramp(blades, (0.2, (58, 150, 30)), (0.5, (104, 200, 44)), (0.8, (176, 236, 84)))
    save("grass", grass)
    save("grass_night", ramp(blades, (0.2, (28, 92, 96)), (0.5, (52, 140, 122)), (0.8, (120, 214, 170))))
    # For land that grows while the game runs. Vertex colours tint it.
    save("ground", ramp(blades, (0.2, (176, 180, 176)), (0.5, (222, 224, 220)), (0.8, (255, 255, 255))))
    sand = noise(n, n, 40, 3, 5) * 0.4 + noise(n, n, 6, 3, 6) * 0.6
    save("sand", ramp(sand, (0.2, (232, 206, 150)), (0.5, (248, 228, 176)), (0.8, (255, 244, 210))))
    rock = noise(n, n, 6, 5, 8)
    ridge = np.abs(noise(n, n, 5, 4, 9) - 0.5) * 2
    rock_t = rock * 0.7 + ridge * 0.4
    save("rock", ramp(rock_t, (0.2, (92, 104, 116)), (0.5, (148, 160, 168)), (0.85, (214, 224, 228))))
    save("rock_night", ramp(rock_t, (0.2, (58, 56, 104)), (0.5, (98, 94, 156)), (0.85, (164, 158, 214))))
    path = noise(n, n, 8, 4, 12)
    cell = np.zeros((n, n)) + 9.0
    second = cell.copy()
    points = rng.random((14, 2))
    for px, py in points:
        dx, dy = np.abs(x - px), np.abs(y - py)
        d = np.sqrt(np.minimum(dx, 1 - dx) ** 2 + np.minimum(dy, 1 - dy) ** 2)
        second = np.where(d < cell, cell, np.minimum(second, d))
        cell = np.minimum(cell, d)
    edge = smooth(0.015, 0.05, second - cell)
    save("path", ramp(edge * 0.75 + path * 0.25, (0.1, (150, 176, 140)), (0.6, (214, 224, 220)), (1, (246, 250, 250))))

    # Glossy tiles, 4x4.
    u, v = (x * 4) % 1, (y * 4) % 1
    border = np.minimum(np.minimum(u, 1 - u), np.minimum(v, 1 - v))
    shine = np.clip(1 - (u + v) * 0.8, 0, 1) * 0.6 + 0.25 * np.exp(-(((u - 0.3) ** 2 + (v - 0.28) ** 2) / 0.02))
    vary = noise(4, 4, 4, 1, 30)[(y * 4).astype(int), (x * 4).astype(int)]
    for name, low, high in [
        ("tiles_blue", (20, 140, 214), (90, 214, 250)),
        ("tiles_white", (206, 226, 236), (244, 252, 255)),
        ("tiles_coral", (244, 128, 110), (255, 186, 150)),
    ]:
        tile = ramp(vary, (0.1, low), (0.9, high))
        tile = over(tile, (255, 255, 255), shine)
        tile = over(tile, (236, 248, 252), 1 - smooth(0.03, 0.06, border))
        save(name, tile)
    rings = noise(n, n, (3, 24), 3, 14)
    wood = ramp(rings, (0.2, (150, 92, 48)), (0.5, (196, 132, 74)), (0.8, (232, 176, 112)))
    wood = over(wood, (90, 52, 24), (1 - smooth(0.0, 0.03, np.minimum((y * 4) % 1, 1 - (y * 4) % 1))) * 0.7)
    save("wood", wood)
    leaf = noise(64, 64, 9, 3, 16)
    save("leaves", ramp(leaf, (0.25, (40, 140, 40)), (0.5, (92, 196, 52)), (0.8, (190, 242, 96))))
    save("leaves_night", ramp(leaf, (0.25, (30, 80, 120)), (0.5, (58, 140, 170)), (0.8, (150, 226, 226))))


def water():
    n = 128
    x, y = grid(n, n)

    def caustic(seed):
        a = np.abs(noise(n, n, 5, 3, seed) - 0.5) + np.abs(noise(n, n, 7, 2, seed + 1) - 0.5)
        return np.clip(1 - a * 4.5, 0, 1) ** 1.5

    c = np.clip(caustic(50) + caustic(60) * 0.7, 0, 1)
    rgba = ramp(c, (0, (30, 160, 220, 120)), (0.4, (90, 208, 240, 150)), (1, (250, 255, 255, 235)))
    save("water", rgba)
    save("water_night", ramp(c, (0, (60, 70, 190, 130)), (0.4, (100, 170, 235, 160)), (1, (220, 255, 250, 235))))
    f = noise(n, n, (22, 3), 3, 70)
    save("waterfall", ramp(f, (0.25, (96, 196, 236, 130)), (0.5, (180, 232, 250, 190)), (0.72, (255, 255, 255, 250))))
    foam = noise(64, 64, 6, 3, 75)
    fx, fy = grid(64, 64)
    d = np.sqrt((fx - 0.5) ** 2 + (fy - 0.5) ** 2) * 2
    a = smooth(0.45, 0.62, foam + 0.25 * (1 - d)) * (1 - smooth(0.7, 1.0, d)) * 230
    save("foam", np.dstack([np.full((64, 64, 3), 255.0), a]), 32)


def sprites():
    n = 64
    x, y = grid(n, n)
    dx, dy = (x - 0.5) * 2, (y - 0.5) * 2
    d = np.sqrt(dx**2 + dy**2)
    disc = 1 - smooth(0.92, 0.99, d)
    # A glass bubble: a bright rim, a big highlight on top, a small one below.
    rim = smooth(0.55, 0.95, d)
    gloss = np.clip(1 - ((dx / 0.62) ** 2 + ((dy + 0.48) / 0.34) ** 2), 0, 1) ** 0.6
    spark = np.exp(-(((dx - 0.38) ** 2 + (dy - 0.5) ** 2) / 0.02))
    a = np.clip(0.12 + 0.62 * rim + 0.75 * gloss + 0.8 * spark, 0, 1) * disc
    color = ramp(np.clip(gloss + spark, 0, 1), (0, (170, 236, 255)), (1, (255, 255, 255)))
    save("bubble", np.dstack([color, a * 255]), 128)
    save("glow", np.repeat((np.clip(1 - d, 0, 1) ** 2 * 255)[..., None], 3, axis=2), 64)
    save("shadow", np.dstack([np.zeros((n, n, 3)), np.clip(1 - d, 0, 1) ** 0.8 * 120]), 64)
    star = np.clip(0.06 / (np.abs(dx) * np.abs(dy) * 12 + 0.05) - 0.1, 0, 1) * np.clip(1 - d, 0, 1)
    save("sparkle", np.repeat((np.clip(star * 1.6, 0, 1) * 255)[..., None], 3, axis=2), 64)
    # Rings that scroll up the teleporter's beam.
    v = (y * 4) % 1
    beam = np.exp(-(((v - 0.5) / 0.14) ** 2)) * 0.8 + 0.25
    beam_color = ramp(y, (0, (40, 180, 255)), (0.5, (90, 255, 235)), (1, (40, 180, 255)))
    save("beam", beam_color * beam[..., None], 64)
    heart = (dx * 1.15) ** 2 + (-dy * 1.1 + 0.15 - np.sqrt(np.abs(dx * 1.15)) * 0.75) ** 2
    save("heart", np.dstack([over(np.full((n, n, 3), (255.0, 90, 130)), (255, 220, 230), gloss * 0.8), (1 - smooth(0.55, 0.68, heart)) * 255]), 64)

    # Grass tufts and flowers, cut out.
    image = Image.new("RGBA", (512, 256))
    draw = ImageDraw.Draw(image)
    r = np.random.default_rng(4)
    for k in range(2):
        for i in range(26):
            bx = 256 * k + r.uniform(50, 206)
            tip = bx + r.uniform(-60, 60) * 0.8
            height = r.uniform(60, 170) if k == 0 else r.uniform(40, 110)
            green = (int(r.uniform(60, 150)), int(r.uniform(170, 236)), int(r.uniform(30, 70)), 255)
            tip = min(max(tip, 256 * k + 8), 256 * k + 248)
            draw.polygon([(bx - 9, 256), (bx + 9, 256), (tip, 256 - height)], fill=green)
        if k == 1:
            for fx, fy, petal in [(90, 90, (255, 255, 255)), (165, 60, (255, 214, 60)), (190, 130, (255, 150, 200))]:
                fx += 256
                draw.line([(fx, fy), (384, 256)], fill=(80, 180, 50, 255), width=7)
                for p in range(6):
                    px, py = fx + 22 * np.cos(p * np.pi / 3), fy + 22 * np.sin(p * np.pi / 3)
                    draw.ellipse([px - 16, py - 16, px + 16, py + 16], fill=petal + (255,))
                draw.ellipse([fx - 13, fy - 13, fx + 13, fy + 13], fill=(255, 176, 30, 255))
    image = image.resize((128, 64), Image.Resampling.LANCZOS)
    data = np.asarray(image).astype(float)
    # Color without a dark fringe.
    solid = data[..., 3:] > 8
    data[..., :3] = np.where(solid, data[..., :3], (110, 200, 50))
    data[..., 3] = np.where(data[..., 3] > 110, 255, 0)
    save("plants", data, 64)


def patterns():
    n = 64
    x, y = grid(n, n)
    for name, a, b in [("stripes_red", (238, 60, 60), (255, 255, 255)), ("stripes_blue", (0, 144, 224), (255, 255, 255))]:
        s = smooth(0.23, 0.27, np.abs(((x * 2) % 1) - 0.5))
        save(name, over(np.full((n, n, 3), np.asarray(a, float)), b, s), 16, False)
    slide = ramp(x, (0, (255, 210, 40)), (0.12, (255, 160, 20)), (0.5, (255, 120, 40)), (0.88, (255, 160, 20)), (1, (255, 210, 40)))
    slide = over(slide, (255, 255, 255), 0.6 * np.exp(-(((x - 0.22) / 0.05) ** 2)) + 0.35 * np.exp(-(((x - 0.75) / 0.08) ** 2)))
    save("slide", slide, 64)
    dots = np.full((n, n, 3), (246.0, 74, 150))
    for px, py, rad in [(0.25, 0.25, 0.16), (0.75, 0.7, 0.2), (0.7, 0.2, 0.09), (0.2, 0.75, 0.1)]:
        dd = np.sqrt((x - px) ** 2 + (y - py) ** 2)
        dots = over(dots, (255, 236, 200), 1 - smooth(rad * 0.85, rad, dd))
    save("mushroom", dots, 64)
    # The skin of the pets, tinted by their color: lighter on top, with a wet highlight.
    skin = ramp(y, (0, (255, 255, 255)), (0.45, (236, 244, 250)), (1, (178, 200, 226)))
    spot = np.exp(-(((np.abs(x - 0.36) / 0.07) ** 2 + ((y - 0.22) / 0.09) ** 2)))
    save("skin", over(skin * np.asarray([0.94, 0.94, 0.94]), (255, 255, 255), spot), 64)
    # Metal and glass of the teleporter.
    r = np.sqrt((x - 0.5) ** 2 + (y - 0.5) ** 2) * 2
    pad = ramp(r, (0, (240, 252, 255)), (0.35, (120, 220, 250)), (0.62, (0, 130, 210)), (0.66, (240, 250, 255)), (0.78, (250, 255, 255)), (0.82, (150, 176, 196)), (1, (226, 238, 246)))
    ang = np.arctan2(y - 0.5, x - 0.5)
    pad = over(pad, (90, 255, 190), (np.abs(((ang / (2 * np.pi) * 8) % 1) - 0.5) < 0.22) * (np.abs(r - 0.72) < 0.035) * 1.0)
    save("pad", pad, 128)


def faces():
    """Eyes and mouths of the pets: 4x2 cells of 64 pixels."""
    k = 4
    image = Image.new("RGBA", (256 * k, 128 * k), (20, 40, 80, 0))
    draw = ImageDraw.Draw(image)

    def ellipse(cx, cy, rx, ry, fill):
        draw.ellipse([(cx - rx) * k, (cy - ry) * k, (cx + rx) * k, (cy + ry) * k], fill=fill)

    def arc(cx, cy, rx, ry, a, b, width=3):
        draw.arc([(cx - rx) * k, (cy - ry) * k, (cx + rx) * k, (cy + ry) * k], a, b, fill=(30, 44, 84, 255), width=width * k)

    dark = (30, 44, 84, 255)
    # normal, blink, happy, sad / asleep, wow, chew, effort
    for i in range(8):
        ox, oy = (i % 4) * 64, (i // 4) * 64
        for side in (-1, 1):
            cx = ox + 32 + side * 15
            if i in (0, 3, 5, 6):
                ry = 14 if i != 5 else 16
                ellipse(cx, oy + 25, 9, ry, dark)
                ellipse(cx - 2, oy + 19, 4, 5, (255, 255, 255, 255))
                ellipse(cx + 2, oy + 31, 5, 4, (70, 160, 240, 255))
                if i == 3:
                    draw.line([((cx - side * 9) * k, (oy + 6) * k), ((cx + side * 8) * k, (oy + 11) * k)], fill=dark, width=3 * k)
            elif i in (1, 4):
                arc(cx, oy + 22, 9, 7, 10, 170)
            elif i == 2:
                arc(cx, oy + 29, 9, 10, 190, 350)
            else:
                draw.line([((cx - side * 8) * k, (oy + 18) * k), ((cx + side * 6) * k, (oy + 25) * k)], fill=dark, width=4 * k)
                draw.line([((cx - side * 8) * k, (oy + 32) * k), ((cx + side * 6) * k, (oy + 25) * k)], fill=dark, width=4 * k)
            ellipse(ox + 32 + side * 24, oy + 42, 6, 4, (255, 130, 150, 120))
        if i in (0, 1):
            arc(ox + 32, oy + 42, 6, 5, 20, 160)
        elif i == 2:
            draw.pieslice([(ox + 22) * k, (oy + 34) * k, (ox + 42) * k, (oy + 58) * k], 0, 180, fill=(214, 60, 90, 255), outline=dark, width=2 * k)
        elif i == 3:
            arc(ox + 32, oy + 54, 7, 6, 200, 340)
        elif i == 4:
            ellipse(ox + 32, oy + 48, 4, 3, dark)
        elif i == 5:
            ellipse(ox + 32, oy + 50, 6, 8, (214, 60, 90, 255))
        elif i == 6:
            ellipse(ox + 32, oy + 48, 9, 5, (214, 60, 90, 255))
        else:
            arc(ox + 32, oy + 48, 8, 3, 0, 360)
    data = np.asarray(image.resize((256, 128), Image.Resampling.LANCZOS)).astype(float)
    save("faces", data, 128)


def ui():
    """Glossy panels, to be stretched as nine patches, and the item icons."""

    def glass(size, radius, top, bottom, alpha=255, border=(255, 255, 255)):
        k = 4
        w, h = size
        mask = Image.new("L", (w * k, h * k))
        ImageDraw.Draw(mask).rounded_rectangle([0, 0, w * k - 1, h * k - 1], radius * k, fill=255)
        inner = Image.new("L", (w * k, h * k))
        ImageDraw.Draw(inner).rounded_rectangle([2 * k, 2 * k, (w - 2) * k - 1, (h - 2) * k - 1], (radius - 2) * k, fill=255)
        mask = np.asarray(mask.resize(size, Image.Resampling.LANCZOS)) / 255.0
        inner = np.asarray(inner.resize(size, Image.Resampling.LANCZOS)) / 255.0
        x, y = grid(w, h)
        body = ramp(y, (0, top), (1, bottom))
        body = over(body, (255, 255, 255), np.where(y < 0.5, 0.55 - 0.5 * y, 0.0))
        body = over(np.full((h, w, 3), np.asarray(border, float)), (0, 0, 0), np.zeros((h, w))) * (1 - inner[..., None]) + body * inner[..., None]
        a = mask * (inner * alpha + (1 - inner) * 255)
        return np.dstack([body, a])

    save("panel", glass((32, 32), 10, (120, 214, 250), (0, 110, 196), 214), 128)
    save("panel_green", glass((32, 32), 10, (190, 244, 110), (60, 164, 20), 240), 128)
    save("panel_dark", glass((32, 32), 10, (70, 110, 160), (10, 30, 76), 214), 128)
    save("bar", glass((16, 16), 7, (170, 255, 120), (40, 180, 40)), 64)

    k = 4
    image = Image.new("RGBA", (256 * k, 128 * k))
    draw = ImageDraw.Draw(image)

    def e(i, cx, cy, rx, ry, fill):
        ox, oy = (i % 8) * 32, (i // 8) * 32
        draw.ellipse([(ox + cx - rx) * k, (oy + cy - ry) * k, (ox + cx + rx) * k, (oy + cy + ry) * k], fill=fill)

    def shine(i, cx=12, cy=11, rx=5, ry=3):
        e(i, cx, cy, rx, ry, (255, 255, 255, 190))

    # berry, melon, cake, soap, float ring, ball, hat, egg / coin, heart, drop, flipper, bow, crown, seed, music
    e(0, 11, 19, 8, 8, (230, 40, 80, 255)), e(0, 21, 21, 8, 8, (210, 20, 70, 255)), e(0, 17, 7, 6, 3, (90, 200, 50, 255)), shine(0, 9, 15, 3, 2)
    e(1, 16, 16, 13, 13, (60, 180, 60, 255)), e(1, 16, 16, 11, 11, (240, 255, 220, 255)), e(1, 16, 16, 9, 9, (250, 80, 90, 255))
    for sx, sy in [(12, 13), (18, 11), (20, 18), (14, 20)]:
        e(1, sx, sy, 1, 2, (50, 30, 30, 255))
    draw.rounded_rectangle([(64 + 5) * k, 12 * k, (64 + 27) * k, 27 * k], 3 * k, fill=(255, 226, 160, 255))
    draw.rounded_rectangle([(64 + 4) * k, 9 * k, (64 + 28) * k, 17 * k], 4 * k, fill=(255, 150, 200, 255)), e(2, 16, 7, 4, 4, (230, 40, 70, 255))
    draw.rounded_rectangle([(96 + 4) * k, 10 * k, (96 + 28) * k, 25 * k], 6 * k, fill=(120, 230, 210, 255)), shine(3, 14, 14, 7, 2)
    e(3, 25, 8, 4, 4, (220, 250, 255, 220)), e(3, 19, 5, 3, 3, (220, 250, 255, 220))
    e(4, 16, 16, 13, 13, (255, 90, 60, 255)), e(4, 16, 4, 4, 2, (255, 255, 255, 255)), e(4, 16, 28, 4, 2, (255, 255, 255, 255)), e(4, 4, 16, 2, 4, (255, 255, 255, 255)), e(4, 28, 16, 2, 4, (255, 255, 255, 255)), e(4, 16, 16, 6, 6, (0, 0, 0, 0))
    e(5, 16, 16, 12, 12, (255, 255, 255, 255))
    ox = 5 * 32
    draw.pieslice([(ox + 4) * k, 4 * k, (ox + 28) * k, 28 * k], 0, 60, fill=(240, 60, 60, 255))
    draw.pieslice([(ox + 4) * k, 4 * k, (ox + 28) * k, 28 * k], 120, 180, fill=(40, 140, 240, 255))
    draw.pieslice([(ox + 4) * k, 4 * k, (ox + 28) * k, 28 * k], 240, 300, fill=(255, 210, 40, 255)), shine(5)
    e(6, 16, 23, 14, 4, (250, 220, 120, 255)), e(6, 16, 15, 8, 8, (250, 220, 120, 255)), draw.rectangle([(192 + 8) * k, 18 * k, (192 + 24) * k, 21 * k], fill=(230, 60, 80, 255))
    e(7, 16, 17, 10, 13, (230, 250, 255, 255)), e(7, 12, 13, 3, 3, (80, 190, 250, 255)), e(7, 20, 19, 4, 4, (80, 190, 250, 255)), e(7, 14, 25, 2, 2, (80, 190, 250, 255))
    e(8, 16, 16, 12, 12, (240, 160, 20, 255)), e(8, 16, 16, 9, 9, (255, 220, 70, 255)), shine(8)
    e(9, 11, 12, 7, 7, (255, 80, 120, 255)), e(9, 21, 12, 7, 7, (255, 80, 120, 255)), draw.polygon([((32 + 4.5) * k, 47 * k), ((32 + 27.5) * k, 47 * k), ((32 + 16) * k, 60 * k)], fill=(255, 80, 120, 255)), shine(9, 10, 10, 3, 2)
    e(10, 16, 20, 9, 9, (60, 180, 250, 255)), draw.polygon([((64 + 8.5) * k, 48 * k), ((64 + 23.5) * k, 48 * k), ((64 + 16) * k, 35 * k)], fill=(60, 180, 250, 255)), shine(10, 13, 20, 2, 4)
    # Left out of the export if unused: flippers, a bow and a crown.
    e(11, 10, 20, 6, 9, (60, 210, 120, 255)), e(11, 22, 20, 6, 9, (60, 210, 120, 255)), e(11, 10, 11, 3, 5, (30, 150, 90, 255)), e(11, 22, 11, 3, 5, (30, 150, 90, 255))
    draw.polygon([((128 + 4) * k, 38 * k), ((128 + 4) * k, 58 * k), ((128 + 16) * k, 48 * k)], fill=(240, 60, 110, 255)), draw.polygon([((128 + 28) * k, 38 * k), ((128 + 28) * k, 58 * k), ((128 + 16) * k, 48 * k)], fill=(240, 60, 110, 255)), e(12, 16, 16, 4, 4, (255, 130, 170, 255))
    draw.polygon([(int((160 + px) * k), int((32 + py) * k)) for px, py in [(5, 25), (3, 9), (10, 16), (16, 6), (22, 16), (29, 9), (27, 25)]], fill=(255, 206, 50, 255))

    def poly(i, points, fill):
        draw.polygon([((i % 8 * 32 + px) * k, (i // 8 * 32 + py) * k) for px, py in points], fill=fill)

    def rect(i, x0, y0, x1, y1, fill, r=2):
        ox, oy = i % 8 * 32, i // 8 * 32
        draw.rounded_rectangle([(ox + x0) * k, (oy + y0) * k, (ox + x1) * k, (oy + y1) * k], r * k, fill=fill)

    # glowcap, pepper, pebble, wood, stone, shell, dust, fluff
    rect(16, 13, 14, 19, 28, (235, 235, 255, 255)), e(16, 16, 13, 12, 9, (110, 120, 255, 255)), e(16, 11, 11, 3, 2, (200, 240, 255, 255)), e(16, 20, 13, 3, 3, (200, 240, 255, 255))
    poly(17, [(9, 11), (23, 11), (20, 22), (12, 30), (15, 21)], (240, 70, 20, 255)), e(17, 16, 11, 8, 5, (240, 70, 20, 255)), rect(17, 14, 3, 18, 9, (90, 180, 50, 255)), shine(17, 13, 13, 2, 3)
    e(18, 16, 19, 10, 7, (150, 160, 175, 255)), shine(18, 12, 16, 4, 2)
    for y in (8, 15, 22):
        rect(19, 4, y, 28, y + 6, (170, 110, 60, 255), 3), e(19, 26, y + 3, 3, 3, (235, 195, 140, 255))
    poly(20, [(4, 26), (7, 12), (16, 5), (26, 11), (29, 26)], (130, 140, 155, 255)), poly(20, [(7, 12), (16, 5), (18, 15), (10, 18)], (190, 200, 212, 255))
    poly(21, [(16, 28), (3, 14), (8, 6), (16, 4), (24, 6), (29, 14)], (255, 180, 170, 255))
    for px in (8, 13, 19, 24):
        draw.line([((5 * 32 + 16) * k, (64 + 27) * k), ((5 * 32 + px) * k, (64 + 7) * k)], fill=(230, 120, 120, 255), width=k)
    for cx, cy, r in [(11, 12, 6), (21, 19, 7), (12, 24, 4), (23, 7, 3)]:
        poly(22, [(cx, cy - r), (cx + r * 0.3, cy - r * 0.3), (cx + r, cy), (cx + r * 0.3, cy + r * 0.3), (cx, cy + r), (cx - r * 0.3, cy + r * 0.3), (cx - r, cy), (cx - r * 0.3, cy - r * 0.3)], (120, 240, 255, 255))
    e(23, 11, 19, 8, 7, (255, 200, 225, 255)), e(23, 20, 20, 9, 7, (255, 200, 225, 255)), e(23, 16, 13, 8, 7, (255, 225, 240, 255))
    # meal, chisel, song, lens, trowel, cookbook, plush, pearl
    e(24, 16, 15, 13, 5, (255, 170, 60, 255)), draw.pieslice([3 * k, (96 + 2) * k, 29 * k, (96 + 28) * k], 0, 180, fill=(90, 170, 230, 255)), e(24, 16, 15, 11, 4, (255, 210, 110, 255))
    poly(25, [(14, 4), (20, 4), (19, 17), (15, 17)], (190, 205, 220, 255)), rect(25, 13, 16, 21, 29, (180, 100, 50, 255), 3)
    rect(26, 6, 3, 26, 29, (255, 250, 230, 255)), e(26, 12, 21, 3, 3, (40, 60, 110, 255)), e(26, 20, 19, 3, 3, (40, 60, 110, 255)), rect(26, 14, 8, 15, 21, (40, 60, 110, 255), 0), rect(26, 22, 7, 23, 19, (40, 60, 110, 255), 0), rect(26, 14, 7, 23, 10, (40, 60, 110, 255), 0)
    e(27, 14, 13, 10, 10, (90, 110, 140, 255)), e(27, 14, 13, 8, 8, (190, 240, 255, 255)), poly(27, [(20, 22), (23, 19), (30, 26), (27, 29)], (180, 100, 50, 255)), shine(27, 11, 10, 3, 2)
    poly(28, [(16, 30), (8, 18), (10, 13), (22, 13), (24, 18)], (180, 195, 210, 255)), rect(28, 14, 2, 18, 14, (240, 100, 70, 255))
    rect(29, 6, 4, 26, 28, (230, 80, 80, 255)), rect(29, 9, 7, 23, 13, (255, 240, 210, 255), 1), rect(29, 6, 25, 26, 28, (255, 255, 255, 255), 1)
    e(30, 9, 8, 5, 5, (200, 140, 90, 255)), e(30, 23, 8, 5, 5, (200, 140, 90, 255)), e(30, 16, 16, 11, 11, (220, 160, 105, 255)), e(30, 16, 20, 5, 4, (250, 220, 180, 255)), e(30, 12, 13, 2, 2, (50, 30, 30, 255)), e(30, 20, 13, 2, 2, (50, 30, 30, 255)), e(30, 16, 18, 2, 1, (50, 30, 30, 255))
    poly(31, [(3, 20), (29, 20), (24, 29), (8, 29)], (255, 170, 190, 255)), e(31, 16, 14, 8, 8, (245, 245, 255, 255)), shine(31, 13, 11, 3, 2)
    data = np.asarray(image.resize((256, 128), Image.Resampling.LANCZOS)).astype(float)
    save("icons", data)

    # What hovers above heads: sun, breeze, cloud, rain / thunder, heart, sleep, music.
    image = Image.new("RGBA", (128 * k, 64 * k))
    draw = ImageDraw.Draw(image)

    def cell(i):
        return i % 4 * 32, i // 4 * 32

    def cloud(i, color, dy=0):
        ox, oy = cell(i)
        for cx, cy, r in [(10, 17, 6), (17, 12, 8), (23, 17, 6)]:
            draw.ellipse([(ox + cx - r) * k, (oy + cy + dy - r) * k, (ox + cx + r) * k, (oy + cy + dy + r) * k], fill=color)
        draw.rounded_rectangle([(ox + 5) * k, (oy + 15 + dy) * k, (ox + 28) * k, (oy + 23 + dy) * k], 4 * k, fill=color)

    for i in range(8):
        a = np.pi / 4 * i
        draw.line([(16 + np.cos(a) * 10) * k, (16 + np.sin(a) * 10) * k, (16 + np.cos(a) * 14) * k, (16 + np.sin(a) * 14) * k], fill=(255, 190, 40, 255), width=3 * k)
    draw.ellipse([8 * k, 8 * k, 24 * k, 24 * k], fill=(255, 220, 70, 255))
    draw.ellipse([(32 + 13) * k, 3 * k, (32 + 28) * k, 18 * k], fill=(255, 215, 70, 255)), cloud(1, (255, 255, 255, 255), 3)
    cloud(2, (225, 232, 242, 255), 2)
    cloud(3, (160, 180, 205, 255), -3)
    cloud(4, (105, 110, 145, 255), -3)
    for px in (9, 16, 23):
        draw.line([(96 + px) * k, 22 * k, (96 + px - 3) * k, 29 * k], fill=(70, 170, 255, 255), width=2 * k)
    draw.polygon([(px * k, (32 + py) * k) for px, py in [(17, 17), (11, 25), (15, 25), (12, 31), (22, 22), (17, 22)]], fill=(255, 225, 60, 255))
    draw.ellipse([(32 + 4) * k, (32 + 5) * k, (32 + 18) * k, (32 + 19) * k], fill=(255, 80, 120, 255)), draw.ellipse([(32 + 14) * k, (32 + 5) * k, (32 + 28) * k, (32 + 19) * k], fill=(255, 80, 120, 255))
    draw.polygon([((32 + 5) * k, (32 + 15) * k), ((32 + 27) * k, (32 + 15) * k), ((32 + 16) * k, (32 + 29) * k)], fill=(255, 80, 120, 255))
    for x0, y0, s in [(5, 14, 11), (18, 5, 8)]:
        draw.line([((64 + x0) * k, (32 + y0) * k), ((64 + x0 + s) * k, (32 + y0) * k), ((64 + x0) * k, (32 + y0 + s) * k), ((64 + x0 + s) * k, (32 + y0 + s) * k)], fill=(255, 255, 255, 255), width=3 * k)
    for cx, cy in [(10, 24), (22, 21)]:
        draw.ellipse([(96 + cx - 4) * k, (32 + cy - 3) * k, (96 + cx + 4) * k, (32 + cy + 3) * k], fill=(120, 70, 220, 255))
    draw.line([(96 + 13) * k, (32 + 24) * k, (96 + 13) * k, (32 + 8) * k, (96 + 25) * k, (32 + 5) * k, (96 + 25) * k, (32 + 21) * k], fill=(120, 70, 220, 255), width=3 * k)
    save("moods", np.asarray(image.resize((128, 64), Image.Resampling.LANCZOS)).astype(float))

    # A drop of water that can be seen in front of white tiles, too.
    image = Image.new("RGBA", (32 * k, 32 * k))
    draw = ImageDraw.Draw(image)
    draw.ellipse([2 * k, 2 * k, 30 * k, 30 * k], fill=(30, 130, 235, 255))
    draw.ellipse([4 * k, 3 * k, 28 * k, 26 * k], fill=(80, 190, 255, 255))
    draw.ellipse([8 * k, 6 * k, 18 * k, 14 * k], fill=(235, 250, 255, 255))
    save("drop", np.asarray(image.resize((32, 32), Image.Resampling.LANCZOS)).astype(float))


if __name__ == "__main__":
    OUT.mkdir(exist_ok=True)
    for step in (skies, grounds, water, sprites, patterns, faces, ui):
        step()
    print(f"Wrote {len(list(OUT.glob('*.png')))} textures")
