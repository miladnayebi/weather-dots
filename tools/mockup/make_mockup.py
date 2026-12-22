#!/usr/bin/env python3
"""Weather Dots design mockup: three 480x480 screens in the dotted-clock style."""
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw

FONT_SRC = Path(__file__).resolve().parents[1] / "dotfont/make_dotfont.py"
src = open(FONT_SRC).read()
i = src.index("GLYPHS = {")
ns = {}
exec(src[i:src.index("}", i) + 1], ns)
G = dict(ns["GLYPHS"])
G["°"] = [0x0C, 0x12, 0x12, 0x0C, 0x00, 0x00]
G["%"] = [0x19, 0x1A, 0x04, 0x08, 0x13, 0x03]
G[":"] = [0x00, 0x04, 0x00, 0x00, 0x04, 0x00]
G["/"] = [0x01, 0x02, 0x04, 0x08, 0x10, 0x00]
G["."] = [0x00, 0x00, 0x00, 0x00, 0x00, 0x04]
G[" "] = [0] * 6

W = 480
SS = 3  # supersampling
BG = (0, 0, 0)
WHITE = (245, 245, 245)
ORANGE = (255, 90, 20)
GREY = (120, 120, 120)
DIM = (55, 55, 55)


def dot(d, x, y, r, c):
    d.ellipse([(x - r) * SS, (y - r) * SS, (x + r) * SS, (y + r) * SS], fill=c)


def glyph_w(ch):
    return 6 if ch in G else 6


def text_width(s, pitch):
    return len(s) * 6 * pitch - pitch


def text(d, s, x, y, pitch, c, anchor="l"):
    """y is the top of the 6-row glyph."""
    if anchor == "c":
        x -= text_width(s, pitch) / 2
    elif anchor == "r":
        x -= text_width(s, pitch)
    r = pitch / 3
    for ch in s:
        rows = G.get(ch, G["?"])
        for ry, bits in enumerate(rows):
            for cx in range(5):
                if bits & (1 << (4 - cx)):
                    dot(d, x + cx * pitch + pitch / 2, y + ry * pitch + pitch / 2, r, c)
        x += 6 * pitch


# Dotted pictograms; '#' white, 'o' orange, '.' grey.
ICONS = {
    "cloud": [
        "......###.......",
        "....##...##.....",
        "...#.......#....",
        "..#.........###.",
        ".#.............#",
        "#..............#",
        "#..............#",
        ".##############.",
    ],
    "sun_cloud": [
        "...o..o.........",
        "o.oooooo.o......",
        "..ooooooo.......",
        "ooooo###oo......",
        "..o##...##......",
        "o#........###...",
        "#............#..",
        "#.............#.",
        ".#############..",
    ],
    "rain": [
        ".....###......",
        "...##...##....",
        "..#.......###.",
        ".#...........#",
        "#............#",
        ".############.",
        "..............",
        "..o...o...o...",
        ".o...o...o....",
        "..............",
        "...o...o...o..",
    ],
    "sun": [
        "....o..o....",
        "o..........o",
        "...oooooo...",
        "..oooooooo..",
        "o.oooooooo.o",
        "..oooooooo..",
        "..oooooooo..",
        "o.oooooooo.o",
        "..oooooooo..",
        "...oooooo...",
        "o..........o",
        "....o..o....",
    ],
}
ICON_COL = {"#": WHITE, "o": ORANGE, ".": None}


def icon(d, name, cx, cy, pitch):
    rows = ICONS[name]
    h, w = len(rows), max(len(r) for r in rows)
    x0, y0 = cx - (w - 1) * pitch / 2, cy - (h - 1) * pitch / 2
    for ry, row in enumerate(rows):
        for rx, ch in enumerate(row):
            c = ICON_COL.get(ch)
            if c:
                dot(d, x0 + rx * pitch, y0 + ry * pitch, pitch / 3, c)


def canvas():
    im = Image.new("RGB", (W * SS, W * SS), BG)
    return im, ImageDraw.Draw(im)


def finish(im):
    im = im.resize((W, W), Image.LANCZOS)
    mask = Image.new("L", (W, W), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, W - 1, W - 1], 60, fill=255)
    out = Image.new("RGB", (W, W), (40, 40, 40))
    out.paste(im, (0, 0), mask)
    return out


def page_dots(d, active):
    for k in range(3):
        dot(d, 222 + k * 18, 414, 4, ORANGE if k == active else DIM)


# --- data (Berlin, today's real Open-Meteo reply, rounded) -----------------
HOURS = ["15", "16", "17", "18", "19", "20", "21", "22", "23", "00", "01", "02"]
TEMPS = [3, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2]
TEMPS = [3.3, 2.8, 2.6, 2.3, 1.6, 1.8, 1.9, 2.0, 2.2, 2.3, 2.4, 2.4]
RAIN = [0, 0, 0, 5, 10, 30, 60, 55, 20, 10, 0, 0]


def screen_now():
    im, d = canvas()
    # ring: next 12 h on a clock face, starting at the current hour (15:00 = 3 o'clock)
    n = 60
    start_h = 3
    for k in range(n):
        a = math.radians(k * 6 - 90)
        x, y = 240 + 222 * math.cos(a), 240 + 222 * math.sin(a)
        hour_from_now = ((k / 5) - start_h) % 12
        hi = int(hour_from_now)
        rain = RAIN[hi]
        if k % 5 == 0:
            r = 5.5 if rain >= 50 else 4.5
        else:
            r = 3
        c = ORANGE if rain >= 50 else (GREY if rain >= 20 else DIM)
        dot(d, x, y, r, c)
    a = math.radians(start_h * 30 - 90)
    dot(d, 240 + 222 * math.cos(a), 240 + 222 * math.sin(a), 8, WHITE)  # now marker

    text(d, "Berlin", 240, 62, 4, GREY, "c")
    icon(d, "cloud", 240, 128, 7)
    text(d, "3", 226, 178, 14, WHITE, "c")
    text(d, "°", 292, 178, 7, WHITE, "l")
    text(d, "Overcast", 240, 278, 5, WHITE, "c")
    text(d, "H 5°  L 2°", 240, 320, 4, GREY, "c")
    text(d, "Rain 21:00", 240, 362, 4, ORANGE, "c")
    page_dots(d, 0)
    return finish(im)


def screen_hourly():
    im, d = canvas()
    text(d, "Next 12 h", 240, 58, 4, GREY, "c")
    x0, x1 = 76, 404
    ytop, ybot = 120, 250
    lo, hi = 0.0, 4.0
    xs = [x0 + k * (x1 - x0) / 11 for k in range(12)]
    ys = [ybot - (t - lo) / (hi - lo) * (ybot - ytop) for t in TEMPS]
    # dotted curve between points
    for k in range(11):
        steps = 6
        for s in range(1, steps):
            f = s / steps
            dot(d, xs[k] + (xs[k + 1] - xs[k]) * f, ys[k] + (ys[k + 1] - ys[k]) * f, 1.6, GREY)
    for k in range(12):
        dot(d, xs[k], ys[k], 5, WHITE if k else ORANGE)
    text(d, "3°", xs[0], ys[0] - 34, 3.5, ORANGE, "c")
    kmin = TEMPS.index(min(TEMPS))
    text(d, "2°", xs[kmin], ys[kmin] + 16, 3.5, WHITE, "c")
    # rain columns (each dot = 20 %)
    text(d, "Rain", 240, 282, 3.5, GREY, "c")
    for k in range(12):
        nd = round(RAIN[k] / 20)
        for j in range(5):
            dot(d, xs[k], 360 - j * 12, 4 if j < nd else 2, ORANGE if j < nd else DIM)
    for k in (0, 3, 6, 9):
        text(d, HOURS[k], xs[k], 382, 3.5, GREY, "c")
    page_dots(d, 1)
    return finish(im)


def screen_days():
    im, d = canvas()
    text(d, "4 days", 240, 58, 4, GREY, "c")
    days = [("Tue", "rain", 2, 5), ("Wed", "rain", 1, 5), ("Thu", "rain", 5, 8), ("Fri", "sun_cloud", 6, 10)]
    lo, hi = 0, 11
    bx0, bx1 = 230, 410
    for r, (name, ic, tmin, tmax) in enumerate(days):
        y = 124 + r * 70
        text(d, name, 52, y - 12, 4, WHITE if r == 0 else GREY)
        icon(d, ic, 172, y, 4)
        text(d, f"{tmin}°", 266, y - 9, 3, GREY, "r")
        n = 12
        for k in range(n):
            t = lo + (hi - lo) * k / (n - 1)
            x = 282 + k * 8.5
            on = tmin <= t + 0.5 and t - 0.5 <= tmax
            dot(d, x, y, 3.5 if on else 1.8, ORANGE if on and r == 0 else (WHITE if on else DIM))
        text(d, f"{tmax}°", 390, y - 9, 3, WHITE, "l")
    page_dots(d, 2)
    return finish(im)


def main(out):
    shots = [screen_now(), screen_hourly(), screen_days()]
    gap = 24
    sheet = Image.new("RGB", (W * 3 + gap * 4, W + gap * 2 + 40), (22, 22, 22))
    dd = ImageDraw.Draw(sheet)
    labels = ["1  Now (ring = next 12 h rain)", "2  Next 12 hours", "3  4-day forecast"]
    for k, s in enumerate(shots):
        x = gap + k * (W + gap)
        sheet.paste(s, (x, gap))
        dd.text((x + 4, W + gap + 10), labels[k], fill=(200, 200, 200))
    sheet.save(out)
    shots[0].save(out.replace(".png", "-now.png"))


if __name__ == "__main__":
    main(sys.argv[1])
