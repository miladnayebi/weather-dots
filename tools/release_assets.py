#!/usr/bin/env python3
"""Regenerate Weather Dots store assets.

    python3 tools/release_assets.py --frames release/frames/now-rain.png \
        release/frames/hours-rain.png release/frames/days-rain.png

Writes release/assets/icon.png (64x64, the app's partly-cloudy icon in its own
dot font), release/website/cover.png (1280x720, from three 480x480 simulator
frames: Now, Next 12 h, 4 days) and release/assets/fonts/NotoSansSC-subset.otf
covering every character in mosaico-ideas.json. Needs Pillow and fontTools,
plus the system DejaVu and Noto Sans CJK fonts.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

from fontTools import subset
from fontTools.ttLib import TTCollection
from PIL import Image, ImageDraw, ImageFont

PROJECT = Path(__file__).resolve().parents[1]
DOT_FONT = PROJECT / "components/app_weather/ui/fonts/MosaicoDots.ttf"
CJK_COLLECTION = Path("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc")
CJK_SC_INDEX = 2  # Simplified Chinese face inside the collection.
FONT = Path("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf")
FONT_BOLD = Path("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf")
BACKGROUND = (0, 0, 0)       # app background
FRAME = (46, 46, 46)
TEXT = (255, 255, 255)       # app white
BODY = (200, 200, 200)
ORANGE = (255, 76, 0)        # app orange #FF4C00
ICON_SIZE = 64
COVER_SIZE = (1280, 720)
SUN_PEEK, CLOUD_PART = "\ue014", "\ue015"   # the app's partly-cloudy layers
FEATURES = (
    "Rain ring for the next 12 hours",
    "12-hour temperature and rain chart",
    "4-day lows and highs",
    "Finds your city, or pick from 143",
    "Open-Meteo: free, no API key",
)


def draw_glyphs(size: int, box: int) -> Image.Image:
    """The two icon layers, centred in a size x size transparent image."""
    image = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    font = ImageFont.truetype(str(DOT_FONT), box)
    draw = ImageDraw.Draw(image)
    for glyph, color in ((SUN_PEEK, ORANGE), (CLOUD_PART, TEXT)):
        left, top, right, bottom = draw.textbbox((0, 0), SUN_PEEK + CLOUD_PART, font=font)
        del right, bottom
        x = (size - draw.textlength(glyph, font=font)) / 2 - left
        y = (size - box) / 2 - top + box * 0.1
        draw.text((x, y), glyph, font=font, fill=color)
    return image


def make_icon(path: Path) -> None:
    scale = 8  # Draw large, then downsample for smooth edges.
    size = ICON_SIZE * scale
    image = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    ImageDraw.Draw(image).rounded_rectangle((0, 0, size - 1, size - 1),
                                            radius=14 * scale, fill=(14, 14, 14))
    image.alpha_composite(draw_glyphs(size, int(size * 0.95)))
    image.resize((ICON_SIZE, ICON_SIZE), Image.LANCZOS).save(path)


def paste_screen(cover: Image.Image, frame: Path, box: tuple[int, int, int]) -> None:
    """Paste a frame as the board's round screen."""
    x, y, size = box
    draw = ImageDraw.Draw(cover)
    draw.ellipse((x - 5, y - 5, x + size + 4, y + size + 4), fill=BACKGROUND,
                 outline=FRAME, width=4)
    shot = Image.open(frame).convert("RGB").resize((size, size), Image.LANCZOS)
    mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, size - 1, size - 1), fill=255)
    cover.paste(shot, (x, y), mask)


def make_cover(path: Path, frames: list[Path]) -> None:
    cover = Image.new("RGB", COVER_SIZE, (14, 14, 14))
    draw = ImageDraw.Draw(cover)
    paste_screen(cover, frames[0], (60, 60, 600))
    title = ImageFont.truetype(str(FONT_BOLD), 76)
    draw.text((720, 64), "Weather", font=title, fill=TEXT)
    draw.text((720 + draw.textlength("Weather ", font=title), 64), "Dots", font=title,
              fill=ORANGE)
    body = ImageFont.truetype(str(FONT), 27)
    for index, line in enumerate(FEATURES):
        y = 178 + index * 44
        draw.ellipse((722, y + 10, 734, y + 22), fill=ORANGE)
        draw.text((750, y), line, font=body, fill=BODY)
    paste_screen(cover, frames[1], (722, 420, 236))
    paste_screen(cover, frames[2], (984, 420, 236))
    cover.save(path)


def make_font_subset(path: Path, manifest: Path) -> None:
    data = json.loads(manifest.read_text(encoding="utf-8"))
    text = "".join(p["name"] + p["description"]
                   for p in data["device"]["presentations"].values())
    unicodes = sorted({ord(ch) for ch in text} | set(range(0x20, 0x7F)))
    collection = TTCollection(str(CJK_COLLECTION))
    font = collection.fonts[CJK_SC_INDEX]
    options = subset.Options()
    options.layout_features = ["*"]
    options.name_IDs = ["*"]
    subsetter = subset.Subsetter(options)
    subsetter.populate(unicodes=unicodes)
    subsetter.subset(font)
    font.save(str(path))


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--frames", nargs=3, type=Path, required=True,
                        help="Now, Next 12 h and 4 days 480x480 simulator frames")
    args = parser.parse_args()
    assets, website = PROJECT / "release/assets", PROJECT / "release/website"
    (assets / "fonts").mkdir(parents=True, exist_ok=True)
    website.mkdir(parents=True, exist_ok=True)
    make_icon(assets / "icon.png")
    make_cover(website / "cover.png", args.frames)
    make_font_subset(assets / "fonts/NotoSansSC-subset.otf", PROJECT / "mosaico-ideas.json")
    print("wrote icon, cover and font subset")


if __name__ == "__main__":
    main()
