# main: device composition root

Initializes platform services, starts Recovery, loads the Fahrenheit setting,
starts the forecast service with the Wi-Fi saved in Vibe Mode, loads the UI
bundle, prepares the display and brightness, starts GSP, Auto-rotate and the
screen timeout, and attaches the weather controller, in that order. It contains
no input handling, animation, drawing or networking rules and exports no headers.

It adapts `app_weather_net` to the controller's `app_weather_source_t`
(`read`, `refresh`, `place_get`, `place_set`), `app_orient` to `rotate_get/set`
and `app_screen` to `dim_get/set`. It owns one setting itself: Fahrenheit, a
`u8` under key `fahrenheit` in NVS namespace `weather_dots` (missing = °C; a
read error keeps °C and does not rewrite NVS).

Private dependencies: `app_config`, `app_display`, `app_orient`, `app_screen`,
`app_weather`, `app_weather_net`, Iris, Recovery, bundle loading, screen
mirroring, Mbed TLS, NVS and logging. Central dependency pins/overrides live in
`idf_component.yml`.

ESP-IDF invokes `app_main()` once in task context; it takes no parameters and
returns after startup. Its private composition context retains only owned opaque
handles; UI/controller lifetime extends until reboot. Wi-Fi credentials are read
with `app_config_load_wifi()`, copied by `app_wnet_start()` and cleared with
`mbedtls_platform_zeroize()`; they are never logged. Missing or invalid
configuration starts the service without Wi-Fi and the UI shows No Wi-Fi.
See [`app_config`](../components/app_config/README.md) for the read contract.
Bundle or display initialization failure leaves Recovery reachable;
other unrecoverable initialization errors use ESP-IDF's error-check policy.
Build/run the project through the workspace launcher described in the root README.
