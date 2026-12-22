// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "app_forecast.h"
#include "esp_gsp.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Opaque weather controller; ownership and threading contracts: ../README.md. */
typedef struct app_weather *app_weather_handle_t;

/** What the forecast service is doing, as last observed. */
typedef enum {
    APP_WEATHER_NO_WIFI = 0,    /**< No usable Wi-Fi credentials or connection. */
    APP_WEATHER_LOADING,        /**< Connected; locating or fetching. */
    APP_WEATHER_FAILED,         /**< The last attempt failed; it retries later. */
    APP_WEATHER_READY,          /**< The last attempt succeeded. */
} app_weather_state_t;

/** A forecast older than this is shown with its update time instead of the
 * rain note: the service updates every 15 minutes, so it missed several. */
#define APP_WEATHER_STALE_S (60 * 60)

/** One reading of the forecast service. */
typedef struct {
    app_weather_state_t state;
    bool has_forecast;          /**< forecast holds a complete forecast */
    app_forecast_t forecast;    /**< newest forecast, kept across failures */
    uint32_t generation;        /**< changes whenever forecast changes */
    uint32_t age_s;             /**< seconds since forecast was fetched */
} app_weather_reading_t;

/** Where the forecast is for. */
typedef struct {
    bool automatic;                         /**< Auto: found from the internet connection */
    bool locating;                          /**< Auto lookup in progress */
    int city;                               /**< app_cities index when !automatic */
    char located[APP_FORECAST_CITY_LEN];    /**< Auto: place found, "" = none yet */
} app_weather_place_t;

/** Forecast source and settings; every callback runs on the GSP UI loop and
 * must not block. refresh asks for a new forecast now and returns true when a
 * request is under way. place_set takes an app_cities index or -1 for Auto and
 * returns true when the source accepted and saved it. units, rotate and dim
 * get/set read and change the Fahrenheit, Auto-rotate and Dim screen settings;
 * a set returns true when the source accepted and saved the value. The
 * controller never rotates or dims anything itself. */
typedef struct {
    void (*read)(void *ctx, app_weather_reading_t *out);
    bool (*refresh)(void *ctx);
    void (*place_get)(void *ctx, app_weather_place_t *out);
    bool (*place_set)(void *ctx, int city);
    bool (*units_get)(void *ctx);
    bool (*units_set)(void *ctx, bool fahrenheit);
    bool (*rotate_get)(void *ctx);
    bool (*rotate_set)(void *ctx, bool enabled);
    bool (*dim_get)(void *ctx);
    bool (*dim_set)(void *ctx, bool enabled);
    void *ctx;
} app_weather_source_t;

/** Value copy for diagnostics; no pointers into private controller state. */
typedef struct {
    app_weather_state_t state;  /**< State last drawn. */
    uint32_t generation;        /**< Forecast generation last drawn; 0 = none. */
    bool stale;                 /**< The update time is shown instead of the rain note. */
    bool fahrenheit;            /**< Units the pages show. */
    bool choosing_city;         /**< The city screen is open. */
    uint32_t ticks;             /**< Refresh ticks since create. */
    uint32_t refresh_requests;  /**< Taps that started an update. */
    uint32_t place_changes;     /**< Cities accepted from the city screen. */
    uint32_t setting_changes;   /**< Settings switches the source accepted. */
    esp_gsp_err_t last_error;   /**< Most recent setter/timer error, or ESP_GSP_OK. */
} app_weather_snapshot_t;

/** Create a controller drawing into ui and reading from *source (copied).
 * ui, out_handle and every source callback must be non-NULL; ui and
 * source->ctx must outlive the controller. Clears *out_handle on failure. */
esp_gsp_err_t app_weather_create(esp_gsp_handle_t ui, const app_weather_source_t *source,
                                 app_weather_handle_t *out_handle);

/** Copy diagnostics; call on the UI loop or after dispatch stops. */
esp_gsp_err_t app_weather_read(app_weather_handle_t handle, app_weather_snapshot_t *out_snapshot);

/** Detach callbacks, stop timers, release the controller and clear *handle.
 * Quiesce dispatch first and keep the borrowed ui alive. Retains the handle if
 * cleanup fails. */
esp_gsp_err_t app_weather_destroy(app_weather_handle_t *handle);

#ifdef __cplusplus
}
#endif
