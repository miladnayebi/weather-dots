// SPDX-License-Identifier: Apache-2.0
#pragma once
/* The device's forecast service: joins the Wi-Fi saved in Vibe Mode, finds
 * where the board is (or uses the chosen city), fetches the Open-Meteo
 * forecast every APP_WNET_UPDATE_S and keeps the newest one, also across
 * restarts. Single instance; every function is thread-safe after start. */
#include <stdbool.h>
#include <stdint.h>

#include "app_config.h"
#include "app_forecast.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_WNET_UPDATE_S (15 * 60)     /**< between successful updates */
#define APP_WNET_RETRY_S 60             /**< first retry after a failure, doubling */
#define APP_WNET_RETRY_MAX_S (10 * 60)  /**< longest wait between retries */

typedef enum {
    APP_WNET_NO_WIFI = 0,   /**< No credentials, or the network dropped. */
    APP_WNET_BUSY,          /**< Connecting, locating or fetching, no result yet. */
    APP_WNET_FAILED,        /**< The last attempt failed; a retry is scheduled. */
    APP_WNET_READY,         /**< The last attempt succeeded. */
} app_wnet_state_t;

typedef struct {
    app_wnet_state_t state;
    bool has_forecast;
    app_forecast_t forecast;    /**< city filled in with the place's name */
    uint32_t generation;        /**< changes whenever forecast changes */
    uint32_t age_s;             /**< since fetched; a forecast kept over a restart counts as old */
} app_wnet_reading_t;

typedef struct {
    bool automatic;                         /**< Auto: located from the internet connection */
    bool locating;                          /**< Auto lookup in progress */
    int city;                               /**< app_cities index when !automatic, else -1 */
    char located[APP_FORECAST_CITY_LEN];    /**< last place Auto found, "" = none */
} app_wnet_place_t;

/** Load the saved place and forecast and, when wifi is non-NULL, join that
 * network and start the update task. Call once after nvs_flash_init().
 * Credentials are copied; the caller still clears *wifi. Returns ESP_OK or
 * the first allocation, Wi-Fi or netif error (no updates then). */
esp_err_t app_wnet_start(const app_config_wifi_t *wifi);

/** Copy the newest forecast and service state. Never blocks for long. */
void app_wnet_read(app_wnet_reading_t *out);

/** Update now (tap). ESP_ERR_INVALID_STATE without a connection. */
esp_err_t app_wnet_refresh(void);

/** Copy the place setting. */
void app_wnet_place_get(app_wnet_place_t *out);

/** Choose an app_cities index, or -1 for Auto. Saved in NVS first; nothing
 * changes if saving fails. Updates at once when online.
 * ESP_ERR_INVALID_ARG for an unknown index. */
esp_err_t app_wnet_place_set(int city);

#ifdef __cplusplus
}
#endif
