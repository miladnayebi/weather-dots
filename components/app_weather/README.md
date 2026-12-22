# app_weather

Draws Weather Dots: the Now page (ring of the next 12 hours' rain, icon,
temperature, high/low and a note), the Next 12 h chart, the 4 days list, the
No Wi-Fi / Loading / No forecast screens, the city screen and the Settings drawer.
It is the same controller on device and Host. It depends only on the public
ESP-GSP API, `app_forecast` (forecast type and weather words), `app_cities` (the
city list) and the bindings generated from `ui/main.json`; it never imports
Wi-Fi, HTTP, BSP, FreeRTOS or `main`. Where the forecast comes from is the
caller's business: it passes an `app_weather_source_t`. `read` reports the
service state and the newest forecast; `refresh` asks for one now; `place_get`
and `place_set` read and choose the place (an `app_cities` index, or -1 for
Auto); `units_get/set`, `rotate_get/set` and `dim_get/set` read and change the
Fahrenheit, Auto-rotate and Dim screen settings. The controller never turns or
dims the display itself.

```c
const app_weather_source_t source = {
    .read = read, .refresh = refresh,
    .place_get = place_get, .place_set = place_set,
    .units_get = units_get, .units_set = units_set,
    .rotate_get = rotate_get, .rotate_set = rotate_set,
    .dim_get = dim_get, .dim_set = dim_set, .ctx = ctx,
};
app_weather_handle_t weather = NULL;
esp_gsp_err_t err = app_weather_create(ui, &source, &weather);
/* If err == ESP_GSP_OK, keep ui, ctx and weather alive while GSP dispatches. */
```

## Behavior

- **Refresh.** A 500 ms UI timer calls `read`. Pages are redrawn only when the
  forecast `generation`, the state, the units or staleness change; every setter
  caches its last value, so an unchanged frame sends nothing to GSP.
- **Now.** Ring dot *i* is the hour *i* o'clock on a 12-hour face. The current
  hour is white; each later hour is orange at 50% rain or more, grey at 20% or
  more, otherwise dark. The note says "<Word> now" (orange) when it is wet now,
  "<Word> HH:00" for the first wet hour, otherwise "Dry next 12 h". With a
  forecast older than `APP_WEATHER_STALE_S`, or without Wi-Fi, it says
  "Updated HH:MM" in grey; while a tap's update runs, "Updating".
- **Status.** Without a forecast the Now page shows No Wi-Fi ("Set up in Vibe
  Mode"), Loading, or No forecast; the charts show dashes.
- **Next 12 h.** 12 columns x 10 rows of temperature on a scale at least 9
  degrees tall (labels at top and bottom), the first column orange; below, 5
  rows of rain per hour, filled from the bottom, one dot per 20%. Hour labels
  every 3 hours.
- **4 days.** Weekday, icon, low and high; the 12-dot bar lights the low..high
  span on one scale shared by all four days; today's bar is orange.
- **Units.** Temperatures arrive in tenths of °C and are rounded once for
  display, after converting to °F when Fahrenheit is on.
- **City screen.** Tap the city name. Up/down step through Auto and the 143
  cities (holding repeats every 120 ms). Auto's detail line shows "Here: X",
  "Locating" or "Not found yet"; a listed city shows its country code. OK calls
  `place_set`; Cancel leaves the place unchanged.
- **Settings.** Swipe up from the bottom edge. Each switch calls its `*_set`
  and keeps the old value when the source refuses the change.

Icons are two text labels in the `MosaicoDots` font (a white layer and an orange
layer); `app_forecast_sky()` maps WMO weather codes to `app_sky_t` and this
component maps each sky, day or night, to its glyphs (U+E010..E01B).

## Contracts

- **Ownership and threading:** the controller owns its private state and
  timer; it runs only on the GSP UI loop. Every source callback runs there too
  and must return quickly; the source is copied, `ui` and `source->ctx` are
  borrowed and must outlive the controller.
- **Errors:** `create` returns `ESP_GSP_ERR_INVALID_ARG` for a NULL argument or
  callback and `ESP_GSP_ERR_NO_MEM` on allocation failure, and rolls back. Setter
  and timer errors are kept in `last_error` for diagnostics; drawing continues.
- **Lifetime:** `destroy` stops the timer and detaches events before freeing;
  quiesce dispatch first.

Generated: `ui/main.json` and `weather_tables.h` come from
`tools/dotfont/make_weather_scene.py`; `ui/fonts/MosaicoDots.ttf` from
`tools/dotfont/make_dotfont.py`. Edit the scripts, not the outputs.
