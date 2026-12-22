// SPDX-License-Identifier: Apache-2.0
/* State, storage and the update task of the forecast service.
 *
 * One task ("wnet_update") does all network work: it waits for the link, finds
 * the place (Auto: IP lookup, then geocoding; a listed city: its coordinates),
 * fetches the forecast, publishes it and saves it. Everything shared with other
 * tasks is in `s_net` under `lock`; the event group wakes the task. */

#include "app_weather_net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_cities.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "wnet_priv.h"

#define NVS_NAMESPACE "weather_dots"
#define NVS_KEY_CITY "city"             /* str: chosen app_cities name; absent or "" = Auto */
#define NVS_KEY_LOCATED "located"       /* blob: last place Auto found */
#define NVS_KEY_FORECAST "forecast"     /* blob: last forecast */
#define STORE_VERSION 1u                /* bump when a stored layout changes */

#define LOOKUP_URL "https://ip-info.com/json_lite"
#define GEOCODE_URL "https://geocoding-api.open-meteo.com/v1/search?count=1&language=en&format=json"
#define FORECAST_URL "https://api.open-meteo.com/v1/forecast"
#define URL_LEN 512
#define BODY_LEN 4096                   /* the forecast reply is about 1.3 KB */

#define TASK_STACK 8192                 /* TLS handshake */
#define TASK_PRIORITY 3
#define BIT_ONLINE BIT0
#define BIT_WAKE BIT1                   /* refresh or place change */
#define US_PER_S 1000000LL

static const char *TAG = "wnet";

/* A place with coordinates, as stored and used for the forecast URL. */
typedef struct {
    uint32_t version;
    char name[APP_FORECAST_CITY_LEN];
    float latitude;
    float longitude;
} stored_place_t;

typedef struct {
    uint32_t version;
    app_forecast_t forecast;
} stored_forecast_t;

static struct {
    SemaphoreHandle_t lock;
    EventGroupHandle_t events;
    /* Guarded by lock. */
    app_wnet_state_t state;
    bool has_forecast;
    app_forecast_t forecast;
    uint32_t generation;
    int64_t fetched_us;                 /* esp_timer time; kept forecasts are older than 0 */
    bool automatic;
    int city;                           /* app_cities index when !automatic */
    bool locating;
    stored_place_t located;             /* name "" = none */
    bool located_this_boot;
} s_net;

/* --- storage --------------------------------------------------------------- */

static bool load_blob(nvs_handle_t nvs, const char *key, void *out, size_t size)
{
    size_t got = size;
    return nvs_get_blob(nvs, key, out, &got) == ESP_OK && got == size &&
           *(const uint32_t *)out == STORE_VERSION;
}

static esp_err_t save(const char *key, const void *blob, size_t size, const char *text)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }
    err = blob ? nvs_set_blob(nvs, key, blob, size) : nvs_set_str(nvs, key, text);
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}

static void load_saved(void)
{
    s_net.automatic = true;
    s_net.city = -1;
    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return;                         /* first start: nothing saved yet */
    }
    char name[APP_CITIES_NAME_MAX + 1];
    size_t len = sizeof(name);
    if (nvs_get_str(nvs, NVS_KEY_CITY, name, &len) == ESP_OK && name[0]) {
        const int city = app_cities_find(name);
        if (city >= 0) {
            s_net.automatic = false;
            s_net.city = city;
        }
    }
    if (!load_blob(nvs, NVS_KEY_LOCATED, &s_net.located, sizeof(s_net.located))) {
        memset(&s_net.located, 0, sizeof(s_net.located));
    }
    s_net.located.name[sizeof(s_net.located.name) - 1] = '\0';
    stored_forecast_t *stored = malloc(sizeof(*stored));
    if (stored && load_blob(nvs, NVS_KEY_FORECAST, stored, sizeof(*stored))) {
        stored->forecast.city[sizeof(stored->forecast.city) - 1] = '\0';
        s_net.forecast = stored->forecast;
        s_net.has_forecast = true;
        s_net.generation = 1;
        /* Its real age is unknown after a restart: show it as old. */
        s_net.fetched_us = -(int64_t)(24 * 60 * 60) * US_PER_S;
        ESP_LOGI(TAG, "Kept the last forecast for %s", s_net.forecast.city);
    }
    free(stored);
    nvs_close(nvs);
}

/* --- network steps (update task only) ---------------------------------------- */

static void set_state(app_wnet_state_t state)
{
    xSemaphoreTake(s_net.lock, portMAX_DELAY);
    s_net.state = state;
    xSemaphoreGive(s_net.lock);
}

/* Auto: city and country from the IP lookup, then coordinates from geocoding. */
static esp_err_t locate(char *body, stored_place_t *out)
{
    size_t len;
    esp_err_t err = wnet_http_get(LOOKUP_URL, body, BODY_LEN, &len);
    char city[APP_FORECAST_PLACE_LEN];
    char country[3];
    if (err == ESP_OK && !app_forecast_parse_ip_place(body, len, city, country)) {
        err = ESP_ERR_INVALID_RESPONSE;
    }
    if (err != ESP_OK) {
        return err;
    }
    char url[URL_LEN] = GEOCODE_URL "&name=";
    bool fits = wnet_url_append_encoded(url, sizeof(url), city);
    if (fits && country[0]) {
        const size_t n = strlen(url);
        fits = (size_t)snprintf(url + n, sizeof(url) - n, "&countryCode=%s", country)
               < sizeof(url) - n;
    }
    if (!fits) {
        return ESP_ERR_INVALID_SIZE;
    }
    err = wnet_http_get(url, body, BODY_LEN, &len);
    *out = (stored_place_t) { .version = STORE_VERSION };
    if (err == ESP_OK && !app_forecast_parse_place(body, len, &out->latitude, &out->longitude,
                                                   out->name, sizeof(out->name))) {
        err = ESP_ERR_NOT_FOUND;
    }
    return err;
}

/* The place to fetch for, locating first when Auto needs it. */
static esp_err_t current_place(char *body, stored_place_t *out)
{
    xSemaphoreTake(s_net.lock, portMAX_DELAY);
    const bool automatic = s_net.automatic;
    const int city = s_net.city;
    const bool need_lookup = automatic && !s_net.located_this_boot;
    stored_place_t known = s_net.located;
    s_net.locating = need_lookup;
    xSemaphoreGive(s_net.lock);

    if (!automatic) {
        const app_cities_city_t *c = app_cities_get((size_t)city);
        if (!c) {
            return ESP_ERR_INVALID_ARG;
        }
        *out = (stored_place_t) { .version = STORE_VERSION, .latitude = c->latitude,
                                  .longitude = c->longitude };
        snprintf(out->name, sizeof(out->name), "%s", c->name);
        return ESP_OK;
    }
    if (!need_lookup) {
        *out = known;
        return ESP_OK;
    }
    stored_place_t found;
    const esp_err_t err = locate(body, &found);
    xSemaphoreTake(s_net.lock, portMAX_DELAY);
    s_net.locating = false;
    const bool still_auto = s_net.automatic;
    if (err == ESP_OK) {
        s_net.located = found;
        s_net.located_this_boot = true;
    }
    xSemaphoreGive(s_net.lock);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Located: %s", found.name);
        const esp_err_t saved = save(NVS_KEY_LOCATED, &found, sizeof(found), NULL);
        if (saved != ESP_OK) {
            ESP_LOGW(TAG, "Could not save the place (%s)", esp_err_to_name(saved));
        }
        *out = found;
        return still_auto ? ESP_OK : ESP_ERR_NOT_FINISHED;
    }
    ESP_LOGW(TAG, "Locating failed (%s)", esp_err_to_name(err));
    if (known.name[0]) {
        *out = known;                   /* the last place found is good enough */
        return ESP_OK;
    }
    return err;
}

static esp_err_t fetch_forecast(char *body, const stored_place_t *place)
{
    char url[URL_LEN];
    const int n = snprintf(url, sizeof(url), FORECAST_URL "?latitude=%.2f&longitude=%.2f"
                           APP_FORECAST_QUERY, (double)place->latitude, (double)place->longitude);
    if (n < 0 || (size_t)n >= sizeof(url)) {
        return ESP_ERR_INVALID_SIZE;
    }
    size_t len;
    esp_err_t err = wnet_http_get(url, body, BODY_LEN, &len);
    stored_forecast_t *stored = calloc(1, sizeof(*stored));
    if (!stored) {
        return ESP_ERR_NO_MEM;
    }
    if (err == ESP_OK && !app_forecast_parse(body, len, &stored->forecast)) {
        err = ESP_ERR_INVALID_RESPONSE;
    }
    if (err == ESP_OK) {
        snprintf(stored->forecast.city, sizeof(stored->forecast.city), "%s", place->name);
        stored->version = STORE_VERSION;
        xSemaphoreTake(s_net.lock, portMAX_DELAY);
        s_net.forecast = stored->forecast;
        s_net.has_forecast = true;
        ++s_net.generation;
        s_net.fetched_us = esp_timer_get_time();
        s_net.state = APP_WNET_READY;
        xSemaphoreGive(s_net.lock);
        ESP_LOGI(TAG, "Forecast for %s updated", place->name);
        const esp_err_t saved = save(NVS_KEY_FORECAST, stored, sizeof(*stored), NULL);
        if (saved != ESP_OK) {
            ESP_LOGW(TAG, "Could not save the forecast (%s)", esp_err_to_name(saved));
        }
    }
    free(stored);
    return err;
}

static void update_task(void *arg)
{
    (void)arg;
    char *body = malloc(BODY_LEN);
    if (!body) {
        ESP_LOGE(TAG, "No memory for the update buffer; no updates");
        set_state(APP_WNET_FAILED);
        vTaskDelete(NULL);
        return;
    }
    uint32_t retry_s = APP_WNET_RETRY_S;
    for (;;) {
        xEventGroupWaitBits(s_net.events, BIT_ONLINE, pdFALSE, pdTRUE, portMAX_DELAY);
        xEventGroupClearBits(s_net.events, BIT_WAKE);
        stored_place_t place;
        esp_err_t err = current_place(body, &place);
        if (err == ESP_OK) {
            err = fetch_forecast(body, &place);
        }
        uint32_t wait_s = APP_WNET_UPDATE_S;
        if (err == ESP_OK) {
            retry_s = APP_WNET_RETRY_S;
        } else if (err == ESP_ERR_NOT_FINISHED) {
            continue;                   /* a city was chosen meanwhile: fetch for it */
        } else {
            ESP_LOGW(TAG, "Update failed (%s); retrying in %u s", esp_err_to_name(err),
                     (unsigned)retry_s);
            if (xEventGroupGetBits(s_net.events) & BIT_ONLINE) {
                set_state(APP_WNET_FAILED);
            }
            wait_s = retry_s;
            retry_s = retry_s * 2 > APP_WNET_RETRY_MAX_S ? APP_WNET_RETRY_MAX_S : retry_s * 2;
        }
        xEventGroupWaitBits(s_net.events, BIT_WAKE, pdTRUE, pdFALSE,
                            pdMS_TO_TICKS((uint64_t)wait_s * 1000));
    }
}

/* --- hooks from Wi-Fi ---------------------------------------------------------- */

void wnet_service_online(void)
{
    xSemaphoreTake(s_net.lock, portMAX_DELAY);
    if (s_net.state == APP_WNET_NO_WIFI) {
        s_net.state = APP_WNET_BUSY;
    }
    xSemaphoreGive(s_net.lock);
    xEventGroupSetBits(s_net.events, BIT_ONLINE | BIT_WAKE);
}

void wnet_service_offline(void)
{
    xEventGroupClearBits(s_net.events, BIT_ONLINE);
    set_state(APP_WNET_NO_WIFI);
}

/* --- public API ------------------------------------------------------------- */

esp_err_t app_wnet_start(const app_config_wifi_t *wifi)
{
    if (s_net.lock) {
        return ESP_ERR_INVALID_STATE;
    }
    s_net.lock = xSemaphoreCreateMutex();
    s_net.events = xEventGroupCreate();
    if (!s_net.lock || !s_net.events) {
        if (s_net.lock) {
            vSemaphoreDelete(s_net.lock);
            s_net.lock = NULL;
        }
        if (s_net.events) {
            vEventGroupDelete(s_net.events);
            s_net.events = NULL;
        }
        return ESP_ERR_NO_MEM;
    }
    s_net.state = APP_WNET_NO_WIFI;
    load_saved();
    if (!wifi) {
        ESP_LOGI(TAG, "No Wi-Fi configured; set it up in Vibe Mode");
        return ESP_OK;
    }
    if (xTaskCreate(update_task, "wnet_update", TASK_STACK, NULL, TASK_PRIORITY, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    set_state(APP_WNET_BUSY);           /* connecting */
    const esp_err_t err = wnet_wifi_start(wifi);
    if (err != ESP_OK) {
        set_state(APP_WNET_NO_WIFI);
        ESP_LOGE(TAG, "Wi-Fi start failed (%s)", esp_err_to_name(err));
        return err;
    }
    return ESP_OK;
}

void app_wnet_read(app_wnet_reading_t *out)
{
    if (!out) {
        return;
    }
    *out = (app_wnet_reading_t) { .state = APP_WNET_NO_WIFI };
    if (!s_net.lock) {
        return;
    }
    const int64_t now = esp_timer_get_time();
    xSemaphoreTake(s_net.lock, portMAX_DELAY);
    out->state = s_net.state;
    out->has_forecast = s_net.has_forecast;
    out->forecast = s_net.forecast;
    out->generation = s_net.generation;
    const int64_t age = (now - s_net.fetched_us) / US_PER_S;
    xSemaphoreGive(s_net.lock);
    out->age_s = !out->has_forecast ? 0 : age > UINT32_MAX ? UINT32_MAX : (uint32_t)age;
}

esp_err_t app_wnet_refresh(void)
{
    if (!s_net.lock || !(xEventGroupGetBits(s_net.events) & BIT_ONLINE)) {
        return ESP_ERR_INVALID_STATE;
    }
    xEventGroupSetBits(s_net.events, BIT_WAKE);
    return ESP_OK;
}

void app_wnet_place_get(app_wnet_place_t *out)
{
    if (!out) {
        return;
    }
    *out = (app_wnet_place_t) { .automatic = true, .city = -1 };
    if (!s_net.lock) {
        return;
    }
    xSemaphoreTake(s_net.lock, portMAX_DELAY);
    out->automatic = s_net.automatic;
    out->city = s_net.automatic ? -1 : s_net.city;
    out->locating = s_net.locating;
    snprintf(out->located, sizeof(out->located), "%s", s_net.located.name);
    xSemaphoreGive(s_net.lock);
}

esp_err_t app_wnet_place_set(int city)
{
    if (!s_net.lock) {
        return ESP_ERR_INVALID_STATE;
    }
    const app_cities_city_t *c = city == -1 ? NULL : app_cities_get((size_t)city);
    if (city != -1 && !c) {
        return ESP_ERR_INVALID_ARG;
    }
    const esp_err_t err = save(NVS_KEY_CITY, NULL, 0, c ? c->name : "");
    if (err != ESP_OK) {
        return err;                     /* nothing changes unless it is saved */
    }
    xSemaphoreTake(s_net.lock, portMAX_DELAY);
    s_net.automatic = c == NULL;
    s_net.city = c ? city : -1;
    if (s_net.automatic) {
        s_net.located_this_boot = false;    /* look again now */
    }
    xSemaphoreGive(s_net.lock);
    xEventGroupSetBits(s_net.events, BIT_WAKE);
    return ESP_OK;
}
