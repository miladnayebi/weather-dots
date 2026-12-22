# app_weather_net

The device's forecast service. It joins the Wi-Fi saved in Vibe Mode (RAM
storage only), finds where the board is and fetches the forecast from
Open-Meteo every 15 minutes. It keeps the newest forecast in memory and in NVS
(namespace `weather_dots`), so a restart shows the last forecast at once, marked
with its update time until a new one arrives.

## Data flow

1. **Place.** Auto (default): `https://ip-info.com/json_lite` gives the city and
   country of the internet connection; the Open-Meteo geocoding API turns them
   into coordinates and an English name. The result is saved (`located`) and
   reused when a later lookup fails. A city chosen on the city screen uses its
   `app_cities` coordinates; its name is saved (`city`; empty = Auto).
2. **Forecast.** `https://api.open-meteo.com/v1/forecast` with the coordinates and
   `APP_FORECAST_QUERY`, parsed by `app_forecast_parse()`; times are local to the
   place (`timezone=auto`), so the app needs no clock or time zone of its own.
3. **Timing.** After a success the next update is due in 15 minutes; after a
   failure in 1 minute, doubling up to 10 minutes. A tap (`app_wnet_refresh()`),
   a new city or a reconnect wakes the task at once. HTTP timeouts and server
   errors are retried twice (1 s, 2 s) within one attempt.

No API key is needed. Requests send only the coordinates and the city name.

## States

`NO_WIFI` without credentials or while disconnected; `BUSY` while connecting
or before the first result; `FAILED` after a failed attempt (a retry is
scheduled); `READY` after a success. A forecast stays available across every
state; `age_s` says how old it is (a forecast kept over a restart counts as a
day old).

## Contracts

- **Ownership and threading:** single instance. `app_wnet_start()` is called
  once from the startup task after `nvs_flash_init()`; the update task owns all
  network work and the HTTP buffer. Shared state is behind one mutex; every
  public function is thread-safe and returns quickly.
- **Errors:** start returns allocation, Wi-Fi or netif errors; without
  credentials it returns `ESP_OK` and stays in `NO_WIFI`. `place_set` saves
  first and changes nothing if saving fails. Storage read errors fall back to
  Auto with no kept forecast; stored blobs carry a version and are ignored when
  the layout changes.
- **Credentials:** copied into the Wi-Fi driver with RAM storage and cleared
  from the temporary config; never logged.

## Files

- `wnet_service.c`: state, storage and the update task.
- `wnet_wifi.c`: station start and reconnects.
- `wnet_http.c`: HTTPS GETs with the certificate bundle, URL encoding.
