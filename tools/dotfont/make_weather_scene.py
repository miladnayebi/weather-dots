#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate components/app_weather/ui/main.json, the Weather Dots scene.

Layout follows the confirmed docs/design/weather-mockup.png. MosaicoDots places
one dot cell at font_size / 10 px with half a cell of side bearing and puts the
6-row glyph block on the baseline (ascent = 0.8 em). Its icons are drawn in
pixels at font_size 100; weather icons are centred on (50, 40) of that frame.

Scene structure (paint order):
  main_view     pages (page_flow, swipe left/right):
                  now_page    ring_00..59, city, icon (white + orange layer),
                              temperature, sky, high/low, note (orange or grey)
                  hours_page  temp_RR_CC dot matrix (12 columns x 10 rows),
                              axis labels, rain_RR_CC (12 x 5), hour labels
                  days_page   4 rows: name, icon, min, 12-dot bar, max
                settings drawer pulled up from the bottom edge (painted last)
  city_view     title, city name and detail, 2 arrows, cancel and ok

Callbacks (action "call", event arg):
  refresh       tap on the Now page's icon or temperature
  open_city     tap on the city name
  city_step     click on an arrow; arg 1 = up (previous), 0 = down (next)
  city_hold     long-press on an arrow (same arg): start repeating
  city_stop     release/cancel on an arrow: stop repeating
  city_cancel, city_ok
  units_toggle, rotate_toggle, dim_toggle   tap on a Settings row

It also writes weather_tables.h next to the ui folder: arrays of the generated
GSP setters for the repeated objects, indexed like the scene.

Usage: python3 make_weather_scene.py ../../components/app_weather/ui/main.json
"""

import json
import math
import os
import sys

SCREEN = 480
FONT = "fonts/MosaicoDots.ttf"
WHITE = "#FFFFFF"
ORANGE = "#FF4C00"          # brand orange, RGB (255, 76, 0)
GREY = "#969696"
DOT_IDLE = "#282828"        # must match COLOR_DOT_IDLE in app_weather

ICON_SIZE = 100             # icons are designed at this size
ICON_CENTRE_PX = 40         # arrow/button/weather centre height above the baseline
ICON_ORIGIN_X = 50          # icon centre x inside its glyph

# Shared with app_weather.c.
RING_DOTS = 60
HOURS = 12
TEMP_ROWS = 10
RAIN_ROWS = 5
DAYS = 4
DAY_BAR_DOTS = 12
HOUR_LABELS = (0, 3, 6, 9)  # columns with an hour label underneath

LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
DIGITS = "0123456789"
DEGREE = "\u00b0"
TEMP_CHARS = DIGITS + "-" + DEGREE
CITY_CHARS = " -.'" + DIGITS + LETTERS
TEXT_CHARS = " -:" + DIGITS + DEGREE + LETTERS
WEEKDAY_CHARS = "FMSTWadehinortu"
GLYPH = {
    "up": "\ue004", "down": "\ue005", "cancel": "\ue006", "ok": "\ue007",
    "switch_on": "\ue008", "switch_off": "\ue009",
}
WX_WHITE = " \ue011\ue012\ue013\ue015\ue016\ue017\ue01a"   # space = no white part
WX_ORANGE = " \ue010\ue014\ue018\ue019\ue01b"

# --- Now page ---
RING_RADIUS = 205
RING_DOT = 8
RING_DOT_MAJOR = 11         # every hour (fifth dot)
CITY_SIZE = 32
CITY_INK_TOP = 80
NOW_ICON_SIZE = 96
NOW_ICON_CENTRE_Y = 146
NOW_TEMP_SIZE = 110
NOW_TEMP_INK_TOP = 202
SKY_SIZE = 44
SKY_INK_TOP = 282
RANGE_SIZE = 36
RANGE_INK_TOP = 324
NOTE_SIZE = 36
NOTE_INK_TOP = 360

# --- shared page furniture ---
TITLE_SIZE = 40
TITLE_INK_TOP = 66
PAGE_DOTS_Y = 402
PAGE_DOT = 8
PAGE_DOT_PITCH = 18
SWIPE_HINT_CENTRE_Y = 428

# --- Next 12 hours page ---
SMALL_SIZE = 30
GRID_X0 = 130
GRID_PITCH_X = 25
TEMP_Y0 = 110               # top row centre
TEMP_PITCH_Y = 14
GRID_DOT = 8
RAIN_Y0 = 290               # top rain row centre
RAIN_PITCH_Y = 12
AXIS_RIGHT = 112
HOUR_LABEL_INK_TOP = 354

# --- 4 days page ---
DAY_ROW_Y0 = 132
DAY_ROW_PITCH = 68
DAY_NAME_X = 46
DAY_NAME_SIZE = 40
DAY_ICON_SIZE = 50
DAY_ICON_X = 168
DAY_MIN_RIGHT = 264
DAY_BAR_X0 = 280
DAY_BAR_PITCH = 9.5
DAY_BAR_DOT = 6
DAY_MAX_X = 396

# --- Settings drawer ---
SETTINGS_LABEL_SIZE = 40
SETTINGS_CAPTION_SIZE = 28
SETTINGS_TEXT_X = 50
SETTINGS_ROW_INK_TOPS = (126, 212, 298)
SETTINGS_CAPTION_GAP = 14
SWITCH_SIZE = 110
SWITCH_CENTRE_X = 375
SETTINGS_ROW_PAD = 10
# (callback/bind prefix, name, on caption, off caption) per row, top to bottom.
SETTINGS_ROWS = (
    ("units", "Fahrenheit", "Shows " + DEGREE + "F", "Shows " + DEGREE + "C"),
    ("rotate", "Auto-rotate", "Top stays on top", "Fixed upright"),
    ("dim", "Dim screen", "Follows board", "Always bright"),
)

# --- City picker ---
CITY_NAME_SIZE = 56
CITY_DETAIL_SIZE = 36


def cell(size):
    return size / 10


def ascent(size):
    return round(size * 0.8)


def glyph_height(size):
    return round(5 * cell(size) + cell(size) * 2 / 3)


def top_for_ink(ink_top, size):
    """Label top that puts the 6-row glyph block's first row at ink_top."""
    return ink_top + glyph_height(size) - ascent(size)


class Scene:
    def __init__(self):
        self.objects = []

    def add(self, obj, parent=None, hidden=False, visible_bind=False):
        obj.setdefault("parent", -1)
        if parent:
            obj["parent_name"] = parent
            obj.pop("parent")
        if hidden:
            obj["hidden"] = True
        if visible_bind:
            obj["bind"] = obj["name"]
            obj["bind_target"] = "visible"
        self.objects.append(obj)
        return obj


def label(name, x, y, w, size, color, text, charset, align="left", h=None):
    obj = {
        "type": "label", "x": round(x), "y": round(y), "w": round(w),
        "h": round(h if h is not None else size),
        "text": text, "font": FONT, "font_size": size, "fg_color": color,
        "text_align": align, "overflow": "clip", "font_charset": charset,
    }
    if name:
        obj["name"] = name
        obj["bind"] = name
    return obj


def text_at(name, ink_top, size, color, text, charset, x=30, w=SCREEN - 60, align="center"):
    return label(name, x, top_for_ink(ink_top, size), w, size, color, text, charset, align)


def icon(name, glyph, centre_x, top, color, h=ICON_SIZE, size=ICON_SIZE):
    """An icon label whose glyph centre lands on centre_x."""
    scale = size / ICON_SIZE
    obj = label(None, centre_x - ICON_ORIGIN_X * scale, top, size, size, color,
                GLYPH[glyph], GLYPH[glyph], h=h * scale)
    if name:
        obj["name"] = name
    return obj


def icon_top(centre_y, size=ICON_SIZE):
    return centre_y - (ascent(size) - ICON_CENTRE_PX * size / ICON_SIZE)


def weather_icon(scene, prefix, centre_x, centre_y, size, parent):
    """White and orange text-bound layers; app_weather sets one glyph in each."""
    scale = size / ICON_SIZE
    top = icon_top(centre_y, size)
    for suffix, color, charset in (("o", ORANGE, WX_ORANGE), ("w", WHITE, WX_WHITE)):
        scene.add(label(f"{prefix}_{suffix}", centre_x - ICON_ORIGIN_X * scale, top,
                        size, size, color, " ", charset), parent)


def dot(name, cx, cy, size, color=DOT_IDLE):
    obj = {"type": "container", "x": round(cx - size / 2), "y": round(cy - size / 2),
           "w": size, "h": size, "radius": size // 2, "bg_color": color}
    if name:
        obj.update({"name": name, "bind": name, "bind_target": "color"})
    return obj


def touch(obj, events):
    """Invisible button over obj's box: labels are not input targets in GSP."""
    return {"type": "button", "x": obj["x"], "y": obj["y"], "w": obj["w"], "h": obj["h"],
            "bg_color": "#00000000", "press_feedback": False, "events": events}


def calls(*pairs):
    return [{"event": event, "action": "call", "target_name": target, **extra}
            for event, target, extra in pairs]


def page_dots(scene, parent, active):
    for k in range(3):
        cx = SCREEN / 2 + (k - 1) * PAGE_DOT_PITCH
        scene.add(dot(None, cx, PAGE_DOTS_Y, PAGE_DOT, ORANGE if k == active else DOT_IDLE),
                  parent)


def page(scene, name, index):
    scene.add({"type": "layer", "name": name, "x": index * SCREEN, "y": 0,
               "w": SCREEN, "h": SCREEN, "bg_color": "#000000"}, "pages")


def now_page(scene):
    page(scene, "now_page", 0)
    for k in range(RING_DOTS):
        angle = math.radians(k * 6 - 90)
        size = RING_DOT_MAJOR if k % 5 == 0 else RING_DOT
        scene.add(dot(f"ring_{k:02d}", SCREEN / 2 + RING_RADIUS * math.cos(angle),
                      SCREEN / 2 + RING_RADIUS * math.sin(angle), size), "now_page")
    city = text_at("city", CITY_INK_TOP, CITY_SIZE, GREY, "Weather", CITY_CHARS,
                   x=90, w=SCREEN - 180)
    scene.add(city, "now_page")
    weather_icon(scene, "now_icon", SCREEN / 2, NOW_ICON_CENTRE_Y, NOW_ICON_SIZE, "now_page")
    scene.add(text_at("now_temp", NOW_TEMP_INK_TOP, NOW_TEMP_SIZE, WHITE, "--", TEMP_CHARS),
              "now_page")
    scene.add(text_at("now_sky", SKY_INK_TOP, SKY_SIZE, WHITE, "Loading", TEXT_CHARS),
              "now_page")
    scene.add(text_at("now_range", RANGE_INK_TOP, RANGE_SIZE, GREY, " ", TEXT_CHARS),
              "now_page")
    # A label binds one property: each note sits in a box that carries visibility.
    for name, color, hidden in (("now_note_hot", ORANGE, False), ("now_note", GREY, True)):
        box = f"{name}_box"
        scene.add({"type": "container", "name": box, "x": 0, "y": 0, "w": SCREEN,
                   "h": SCREEN}, "now_page", hidden=hidden, visible_bind=True)
        scene.add(text_at(name, NOTE_INK_TOP, NOTE_SIZE, color, " ", TEXT_CHARS, x=60,
                          w=SCREEN - 120), box)
    page_dots(scene, "now_page", 0)
    # Tap the icon or temperature to update now; tap the city to choose one.
    top = round(NOW_ICON_CENTRE_Y - 50)
    bottom = NOW_TEMP_INK_TOP + glyph_height(NOW_TEMP_SIZE) + 10
    scene.add(touch({"x": 110, "y": top, "w": SCREEN - 220, "h": bottom - top},
                    calls(("click", "refresh", {}))), "now_page")
    area = {"x": city["x"], "y": city["y"] - 8, "w": city["w"], "h": city["h"] + 16}
    scene.add(touch(area, calls(("click", "open_city", {}))), "now_page")


def hours_page(scene):
    page(scene, "hours_page", 1)
    scene.add(text_at(None, TITLE_INK_TOP, TITLE_SIZE, GREY, "Next 12 h", "Next 12 h"),
              "hours_page")
    for r in range(TEMP_ROWS):
        for c in range(HOURS):
            scene.add(dot(f"temp_{r:02d}_{c:02d}", GRID_X0 + c * GRID_PITCH_X,
                          TEMP_Y0 + r * TEMP_PITCH_Y, GRID_DOT), "hours_page")
    for name, centre_y in (("hours_hi", TEMP_Y0),
                           ("hours_lo", TEMP_Y0 + (TEMP_ROWS - 1) * TEMP_PITCH_Y)):
        ink_top = centre_y - glyph_height(SMALL_SIZE) / 2
        scene.add(text_at(name, ink_top, SMALL_SIZE, GREY, "--", TEMP_CHARS, x=20,
                          w=AXIS_RIGHT - 20, align="right"), "hours_page")
    rain_mid = RAIN_Y0 + (RAIN_ROWS - 1) * RAIN_PITCH_Y / 2
    scene.add(text_at(None, rain_mid - glyph_height(SMALL_SIZE) / 2, SMALL_SIZE, GREY,
                      "Rain", "Rain", x=20, w=AXIS_RIGHT - 20, align="right"), "hours_page")
    for r in range(RAIN_ROWS):
        for c in range(HOURS):
            scene.add(dot(f"rain_{r:02d}_{c:02d}", GRID_X0 + c * GRID_PITCH_X,
                          RAIN_Y0 + r * RAIN_PITCH_Y, GRID_DOT), "hours_page")
    for k, column in enumerate(HOUR_LABELS):
        cx = GRID_X0 + column * GRID_PITCH_X
        scene.add(text_at(f"hour_{k}", HOUR_LABEL_INK_TOP, SMALL_SIZE, GREY, "--", DIGITS + "-",
                          x=cx - 30, w=60), "hours_page")
    page_dots(scene, "hours_page", 1)


def days_page(scene):
    page(scene, "days_page", 2)
    scene.add(text_at(None, TITLE_INK_TOP, TITLE_SIZE, GREY, "4 days", "4 days"), "days_page")
    for r in range(DAYS):
        cy = DAY_ROW_Y0 + r * DAY_ROW_PITCH
        scene.add(text_at(f"day{r}_name", cy - glyph_height(DAY_NAME_SIZE) / 2, DAY_NAME_SIZE,
                          WHITE if r == 0 else GREY, "---", WEEKDAY_CHARS + "-",
                          x=DAY_NAME_X - 2, w=90, align="left"), "days_page")
        weather_icon(scene, f"day{r}_icon", DAY_ICON_X, cy, DAY_ICON_SIZE, "days_page")
        small_top = cy - glyph_height(SMALL_SIZE) / 2
        scene.add(text_at(f"day{r}_min", small_top, SMALL_SIZE, GREY, "-", TEMP_CHARS,
                          x=DAY_MIN_RIGHT - 80, w=80, align="right"), "days_page")
        for k in range(DAY_BAR_DOTS):
            scene.add(dot(f"day{r}_bar_{k:02d}", DAY_BAR_X0 + k * DAY_BAR_PITCH, cy,
                          DAY_BAR_DOT), "days_page")
        scene.add(text_at(f"day{r}_max", small_top, SMALL_SIZE, WHITE, "-", TEMP_CHARS,
                          x=DAY_MAX_X - 2, w=80, align="left"), "days_page")
    page_dots(scene, "days_page", 2)


def settings_drawer(scene):
    """Full-screen drawer pulled up from the bottom edge, painted over the pages."""
    scene.add({"type": "drawer", "name": "settings", "x": 0, "y": 0, "w": SCREEN,
               "h": SCREEN, "edge": "bottom", "open": False, "bg_color": "#000000"},
              "main_view")
    scene.add(text_at(None, TITLE_INK_TOP, TITLE_SIZE, GREY, "Settings", "Settings"),
              "settings")
    name_chars = "".join(sorted({c for row in SETTINGS_ROWS for c in row[1]}))
    caption_chars = "".join(sorted({c for row in SETTINGS_ROWS for c in row[2] + row[3]}))
    text_w = SWITCH_CENTRE_X - 60 - SETTINGS_TEXT_X
    scale = SWITCH_SIZE / ICON_SIZE
    for (prefix, name, on_text, off_text), ink_top in zip(SETTINGS_ROWS,
                                                         SETTINGS_ROW_INK_TOPS):
        caption_ink_top = ink_top + glyph_height(SETTINGS_LABEL_SIZE) + SETTINGS_CAPTION_GAP
        ink_bottom = caption_ink_top + glyph_height(SETTINGS_CAPTION_SIZE)
        scene.add(label(None, SETTINGS_TEXT_X, top_for_ink(ink_top, SETTINGS_LABEL_SIZE),
                        text_w, SETTINGS_LABEL_SIZE, WHITE, name, name_chars), "settings")
        centre_y = (ink_top + ink_bottom) / 2
        switch_top = centre_y - (ascent(ICON_SIZE) - ICON_CENTRE_PX) * scale
        caption_top = top_for_ink(caption_ink_top, SETTINGS_CAPTION_SIZE)
        for state, color, text, hidden in (("on", ORANGE, on_text, False),
                                           ("off", GREY, off_text, True)):
            scene.add(icon(f"{prefix}_{state}", f"switch_{state}", SWITCH_CENTRE_X, switch_top,
                           color, size=SWITCH_SIZE), "settings", hidden=hidden,
                      visible_bind=True)
            caption = label(None, SETTINGS_TEXT_X, caption_top, text_w, SETTINGS_CAPTION_SIZE,
                            color, text, caption_chars)
            caption["name"] = f"{prefix}_{state}_caption"
            scene.add(caption, "settings", hidden=hidden, visible_bind=True)
        row_area = {"x": SETTINGS_TEXT_X - 10, "y": round(ink_top - SETTINGS_ROW_PAD),
                    "w": SCREEN - 2 * (SETTINGS_TEXT_X - 10),
                    "h": round(ink_bottom - ink_top + 2 * SETTINGS_ROW_PAD)}
        scene.add(touch(row_area, calls(("click", f"{prefix}_toggle", {}))), "settings")

    done = icon(None, "ok", SCREEN / 2, icon_top(400), ORANGE)
    scene.add(done, "settings")
    scene.add(touch(done, [{"event": "click", "action": "drawer_close",
                            "target_name": "settings", "animated": True}]), "settings")


def arrow(scene, parent, centre_y, up):
    obj = icon(None, "up" if up else "down", SCREEN / 2, icon_top(centre_y), ORANGE, h=80)
    arg = {"arg": 1 if up else 0}
    scene.add(obj, parent)
    scene.add(touch(obj, calls(("click", "city_step", arg), ("long", "city_hold", arg),
                               ("release", "city_stop", {}), ("cancel", "city_stop", {}))),
              parent)


def city_view(scene):
    scene.add({"type": "container", "name": "city_view", "x": 0, "y": 0,
               "w": SCREEN, "h": SCREEN, "bg_color": "#000000"}, hidden=True,
              visible_bind=True)
    scene.add(text_at(None, TITLE_INK_TOP, TITLE_SIZE, GREY, "City", "City"), "city_view")
    name_ink_top = 190
    scene.add(text_at("city_name", name_ink_top, CITY_NAME_SIZE, WHITE, "Auto", CITY_CHARS),
              "city_view")
    detail_ink_top = name_ink_top + glyph_height(CITY_NAME_SIZE) + 22
    # Orange while Auto shows where the weather is from, grey for a listed city.
    for name, color, hidden in (("city_detail_auto", ORANGE, False),
                                ("city_detail", GREY, True)):
        box = f"{name}_box"
        scene.add({"type": "container", "name": box, "x": 0, "y": 0, "w": SCREEN,
                   "h": SCREEN}, "city_view", hidden=hidden, visible_bind=True)
        scene.add(text_at(name, detail_ink_top, CITY_DETAIL_SIZE, color, "Locating",
                          CITY_CHARS + ":"), box)
    arrow(scene, "city_view", name_ink_top - 45, True)
    arrow(scene, "city_view", detail_ink_top + glyph_height(CITY_DETAIL_SIZE) + 40, False)
    for glyph, centre_x, color, callback in (("cancel", 190, GREY, "city_cancel"),
                                             ("ok", 290, ORANGE, "city_ok")):
        obj = icon(None, glyph, centre_x, icon_top(400), color)
        scene.add(obj, "city_view")
        scene.add(touch(obj, calls(("click", callback, {}))), "city_view")


def main(output):
    scene = Scene()
    scene.add({"type": "container", "x": 0, "y": 0, "w": SCREEN, "h": SCREEN,
               "bg_color": "#000000"})
    scene.add({"type": "container", "name": "main_view", "x": 0, "y": 0,
               "w": SCREEN, "h": SCREEN}, visible_bind=True)
    scene.add({"type": "page_flow", "name": "pages", "x": 0, "y": 0, "w": SCREEN,
               "h": SCREEN, "page_count": 3, "selected": 0, "axis": "horizontal",
               "cyclic": False, "bar_height": 0,
               "pages": ["now_page", "hours_page", "days_page"]}, "main_view")
    now_page(scene)
    hours_page(scene)
    days_page(scene)
    # Hint for the Settings drawer, which opens with a pull from the bottom edge.
    hint = icon(None, "up", SCREEN / 2, icon_top(SWIPE_HINT_CENTRE_Y, 60), GREY, h=80, size=60)
    scene.add(hint, "main_view")
    settings_drawer(scene)
    city_view(scene)
    document = {
        "screen": "weather", "w": SCREEN, "h": SCREEN, "screen_bg": "#000000",
        "font": FONT, "default_font_size": SKY_SIZE, "swipe": False,
        "objects": scene.objects,
    }
    with open(output, "w", encoding="utf-8") as fh:
        json.dump(document, fh, indent=1, ensure_ascii=False)
        fh.write("\n")


def setter(name, kind):
    return f"gsp_weather_{name}_set_{kind}"


def tables(path):
    def table(ctype, cname, names, kind, per_line=2):
        rows = [", ".join(setter(n, kind) for n in names[i:i + per_line])
                for i in range(0, len(names), per_line)]
        return [f"static const {ctype} {cname}[] = {{"] + [f"    {r}," for r in rows] + ["};", ""]

    lines = [
        "// SPDX-License-Identifier: Apache-2.0",
        "// Generated by tools/dotfont/make_weather_scene.py. Do not edit.",
        "// Generated GSP setters for the scene's repeated objects; include once.",
        "#pragma once",
        "",
        '#include "bundle_gsp.h"',
        "",
        "typedef esp_gsp_err_t (*weather_color_fn)(esp_gsp_handle_t, uint32_t);",
        "typedef esp_gsp_err_t (*weather_text_fn)(esp_gsp_handle_t, const char *);",
        "",
        f"#define WEATHER_RING_DOTS {RING_DOTS}",
        f"#define WEATHER_HOURS {HOURS}",
        f"#define WEATHER_TEMP_ROWS {TEMP_ROWS}",
        f"#define WEATHER_RAIN_ROWS {RAIN_ROWS}",
        f"#define WEATHER_DAYS {DAYS}",
        f"#define WEATHER_DAY_BAR_DOTS {DAY_BAR_DOTS}",
        f"#define WEATHER_HOUR_LABELS {len(HOUR_LABELS)}",
        f"#define WEATHER_HOUR_LABEL_STEP {HOUR_LABELS[1] - HOUR_LABELS[0]}",
        "",
    ]
    lines += table("weather_color_fn", "RING_SET", [f"ring_{k:02d}" for k in range(RING_DOTS)],
                   "color_rgb888")
    lines += table("weather_color_fn", "TEMP_SET",
                   [f"temp_{r:02d}_{c:02d}" for r in range(TEMP_ROWS) for c in range(HOURS)],
                   "color_rgb888")
    lines += table("weather_color_fn", "RAIN_SET",
                   [f"rain_{r:02d}_{c:02d}" for r in range(RAIN_ROWS) for c in range(HOURS)],
                   "color_rgb888")
    lines += table("weather_color_fn", "DAY_BAR_SET",
                   [f"day{r}_bar_{k:02d}" for r in range(DAYS) for k in range(DAY_BAR_DOTS)],
                   "color_rgb888")
    lines += table("weather_text_fn", "HOUR_LABEL_SET",
                   [f"hour_{k}" for k in range(len(HOUR_LABELS))], "text")
    for part in ("name", "min", "max", "icon_w", "icon_o"):
        lines += table("weather_text_fn", f"DAY_{part.upper()}_SET",
                       [f"day{r}_{part}" for r in range(DAYS)], "text")
    with open(path, "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
    tables(os.path.join(os.path.dirname(os.path.abspath(sys.argv[1])), "..", "weather_tables.h"))
