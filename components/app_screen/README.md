# app_screen

Makes the app follow the board's Vibe Mode display settings: the user's
brightness, and the screen timeout. After the timeout passes with no touch the
screen dims but keeps showing the weather; a tap brings full brightness back and is
not delivered to the UI.

```c
app_screen_prefs_t prefs;
app_screen_prefs_load(&prefs);                 /* after nvs_flash_init() */
app_display_set_brightness(NULL, prefs.brightness);
app_screen_attach_touch(display.touch);        /* before GSP starts */
/* ... esp_gsp_esp_lcd_start() ... */
const app_screen_config_t screen = { .prefs = prefs, .apply = set_brightness };
app_screen_start(&screen);
```

## Settings read

From the `sysmeta` NVS partition, namespace `vibe_prefs`, opened read-only
(see the workspace's `docs/vibe-settings.md`). Vibe Mode's values are never
written.

| Key | Use | Missing or out of range |
| --- | --- | --- |
| `brightness` (`u32`, 20..100) | panel percent | 80 |
| `timeout` (`u32` seconds, 0..600) | idle time before dimming; 0 never dims | 0 |

The values are read once at start; Vibe Mode runs as separate firmware, so they
cannot change while the app runs.

The app's own **Dim screen** setting (`app_screen_dim_get()` /
`app_screen_dim_set()`, the Settings drawer switch) decides whether the timeout
is followed. It is saved in the app's NVS, namespace `weather_dots`, key
`dim_screen` (`u8`, default 1). Off keeps full brightness and, if the screen is
dimmed, wakes it; on restarts the idle time. A change applies at once.

## Behavior

- Dim level: a quarter of the user's brightness, at least 5% (80% dims to 20%,
  Vibe's own always-on level; 20% dims to 5%). `screen_policy.c`.
- Every touch reading restarts the idle time. While dimmed, a press is hidden
  from the UI and wakes the screen; the same finger stays hidden until it lifts,
  so the wake tap never presses anything.
- A failed dim is retried after another idle period. A failed wake is retried
  every second, and touches stay hidden until it succeeds.
- No hardware sleep: Wi-Fi time sync, the seconds and Auto-rotate keep running.

## Contracts

- **Single instance**, started once from the startup task. No `apply`:
  `ESP_ERR_INVALID_ARG`; second start: `ESP_ERR_INVALID_STATE`; task creation
  failure: `ESP_ERR_NO_MEM` (the screen never dims). With timeout 0 no task is
  created. There is no stop.
- **Threading:** the screen task (priority 2) owns dimming and waking and is the
  only caller of `apply`. The touch filter runs on the GSP UI task and owns the
  wake filter. They share the dimmed flag,
  the wake request and the last-touch tick as atomics.
- `app_screen_attach_touch()` wraps the touch driver's `get_xy` reader, which
  `esp_lcd_touch` calls on every poll, including when the finger lifts. A hidden
  touch reads as no touch. The `process_coordinates` hook is not used: it never
  sees a release, and hiding a touch there fails the driver's track-ID read.
  Call it before GSP starts reading the handle.

## Files

- `app_screen.c`: settings, touch filter and task. `screen_policy.c` with
  `private/screen_policy.h`: pure limits, dim level and wake-tap filter.
