// SPDX-License-Identifier: Apache-2.0
#include <stdio.h>

#include "app_config.h"
#include "app_display.h"
#include "app_orient.h"
#include "app_screen.h"
#include "app_weather.h"
#include "app_weather_net.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "iris_ota_support.h"
#include "iris_screen_mirror.h"
#include "mbedtls/platform_util.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "ui_bundle.h"

#define NVS_NAMESPACE "weather_dots"    /* shared with app_weather_net */
#define NVS_KEY_FAHRENHEIT "fahrenheit" /* u8, default 0 (Celsius) */

static const char *TAG = "weather_dots";

/* The composition root retains owned handles, never controller internals. */
static struct {
    esp_gsp_handle_t ui;
    app_weather_handle_t weather;
} application;

/* --- adapters from the forecast service; run on the UI loop ----------------- */

static void read_weather(void *ctx, app_weather_reading_t *out)
{
    (void)ctx;
    app_wnet_reading_t reading;
    app_wnet_read(&reading);
    static const app_weather_state_t STATES[] = {
        [APP_WNET_NO_WIFI] = APP_WEATHER_NO_WIFI,
        [APP_WNET_BUSY] = APP_WEATHER_LOADING,
        [APP_WNET_FAILED] = APP_WEATHER_FAILED,
        [APP_WNET_READY] = APP_WEATHER_READY,
    };
    *out = (app_weather_reading_t) {
        .state = reading.state <= APP_WNET_READY ? STATES[reading.state] : APP_WEATHER_LOADING,
        .has_forecast = reading.has_forecast,
        .forecast = reading.forecast,
        .generation = reading.generation,
        .age_s = reading.age_s,
    };
}

static bool refresh_weather(void *ctx)
{
    (void)ctx;
    return app_wnet_refresh() == ESP_OK;
}

static void get_place(void *ctx, app_weather_place_t *out)
{
    (void)ctx;
    app_wnet_place_t place;
    app_wnet_place_get(&place);
    *out = (app_weather_place_t) {
        .automatic = place.automatic, .locating = place.locating, .city = place.city,
    };
    snprintf(out->located, sizeof(out->located), "%s", place.located);
}

static bool set_place(void *ctx, int city)
{
    (void)ctx;
    const esp_err_t err = app_wnet_place_set(city);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "City not changed (%s)", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

/* Fahrenheit is this app's own setting; only the UI loop reads or writes it. */
static bool s_fahrenheit;

static void load_units(void)
{
    nvs_handle_t nvs;
    uint8_t value = 0;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK) {
        if (nvs_get_u8(nvs, NVS_KEY_FAHRENHEIT, &value) != ESP_OK) {
            value = 0;
        }
        nvs_close(nvs);
    }
    s_fahrenheit = value != 0;
}

static bool get_units(void *ctx)
{
    (void)ctx;
    return s_fahrenheit;
}

static bool set_units(void *ctx, bool fahrenheit)
{
    (void)ctx;
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_u8(nvs, NVS_KEY_FAHRENHEIT, fahrenheit ? 1 : 0);
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Units not changed (%s)", esp_err_to_name(err));
        return false;
    }
    s_fahrenheit = fahrenheit;
    return true;
}

static bool get_auto_rotate(void *ctx)
{
    (void)ctx;
    return app_orient_auto_get();
}

static bool set_auto_rotate(void *ctx, bool enabled)
{
    (void)ctx;
    const esp_err_t err = app_orient_auto_set(enabled);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Auto-rotate not changed (%s)", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

static bool get_dim_screen(void *ctx)
{
    (void)ctx;
    return app_screen_dim_get();
}

static bool set_dim_screen(void *ctx, bool enabled)
{
    (void)ctx;
    const esp_err_t err = app_screen_dim_set(enabled);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Dim screen not changed (%s)", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

/* Runs on the orientation task: the only caller of app_display_set_turn(). */
static esp_err_t turn_display(void *ctx, app_orient_turn_t turn)
{
    (void)ctx;
    return app_display_set_turn(application.ui, (uint16_t)turn);
}

/* Runs on the screen task: the only caller after GSP starts. */
static esp_err_t set_screen_brightness(void *ctx, uint8_t percent)
{
    (void)ctx;
    return app_display_set_brightness(application.ui, percent);
}

static void start_forecast_service(void)
{
    /* Wi-Fi is provisioned in Vibe Mode; app_weather_net copies what it needs. */
    app_config_wifi_t wifi;
    const esp_err_t wifi_err = app_config_load_wifi(&wifi);
    if (wifi_err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "Wi-Fi unconfigured; set it up in Vibe Mode");
    } else if (wifi_err != ESP_OK) {
        ESP_LOGW(TAG, "Shared Wi-Fi configuration unavailable (%s); check Vibe Mode settings",
                 esp_err_to_name(wifi_err));
    }
    /* A failure leaves the app showing "No Wi-Fi" or the kept forecast. */
    ESP_ERROR_CHECK_WITHOUT_ABORT(app_wnet_start(wifi_err == ESP_OK ? &wifi : NULL));
    mbedtls_platform_zeroize(&wifi, sizeof(wifi));
}

void app_main(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    ESP_ERROR_CHECK(nvs_flash_init());
    /* Recovery must remain reachable even when the UI bundle cannot be loaded. */
    iris_ota_support_start();
    load_units();
    start_forecast_service();

    esp_gsp_config_t config;
    const esp_err_t err = ui_bundle_open(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GSP UI unavailable (0x%x); Recovery RPC remains active", err);
        return;
    }
    esp_gsp_esp_lcd_config_t display;
    const esp_err_t display_err = app_display_init(&display);
    if (display_err != ESP_OK) {
        ESP_LOGE(TAG, "Display unavailable (0x%x); Recovery RPC remains active", display_err);
        return;
    }
    /* Follow the board: Vibe Mode's brightness now, its screen timeout once
     * the UI runs. A failed brightness write leaves the boot brightness. */
    app_screen_prefs_t screen;
    app_screen_prefs_load(&screen);
    ESP_ERROR_CHECK_WITHOUT_ABORT(app_display_set_brightness(NULL, screen.brightness));
    app_screen_attach_touch(display.touch);
    ESP_ERROR_CHECK(iris_screen_mirror_init());
    ESP_ERROR_CHECK(esp_gsp_esp_lcd_start(&config, &display, &application.ui));
    ESP_ERROR_CHECK(iris_screen_mirror_attach(application.ui));
    /* Without the orientation task the picture simply stays upright. */
    const app_orient_config_t orient = { .apply = turn_display };
    ESP_ERROR_CHECK_WITHOUT_ABORT(app_orient_start(&orient));
    /* Without the screen task the screen simply never dims. */
    const app_screen_config_t screen_config = { .prefs = screen, .apply = set_screen_brightness };
    ESP_ERROR_CHECK_WITHOUT_ABORT(app_screen_start(&screen_config));
    const app_weather_source_t source = {
        .read = read_weather, .refresh = refresh_weather,
        .place_get = get_place, .place_set = set_place,
        .units_get = get_units, .units_set = set_units,
        .rotate_get = get_auto_rotate, .rotate_set = set_auto_rotate,
        .dim_get = get_dim_screen, .dim_set = set_dim_screen,
    };
    ESP_ERROR_CHECK(app_weather_create(application.ui, &source, &application.weather));
    /* GSP retains the timer context. Device UI/controller live until reboot;
     * teardown requires quiescing GSP before app_weather_destroy(), then closing UI. */
    ESP_LOGI(TAG, "Weather Dots ready");
}
