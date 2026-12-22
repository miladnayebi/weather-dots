// SPDX-License-Identifier: Apache-2.0
/* Desktop forecast source for the GSP simulator. It parses a saved Open-Meteo
 * reply with the same app_forecast parser the device uses.
 *
 * Environment variables cover the states the device can be in:
 *   WEATHER_DOTS_SIM_STATE    "ready" (default), "loading", "no_wifi", "failed"
 *                             or "stale" (ready, but fetched two hours ago)
 *   WEATHER_DOTS_SIM_FIXTURE  fixture name in host/fixtures without ".json"
 *                             (default "berlin"; also "rainy", "snow_night")
 *   WEATHER_DOTS_SIM_UNITS    "f" starts in Fahrenheit
 *   WEATHER_DOTS_SIM_ROTATE   "off" starts with Auto-rotate off (nothing turns)
 *   WEATHER_DOTS_SIM_DIM      "off" starts with Dim screen off (nothing dims)
 * A tap on the Now page pretends to update: Loading for SIM_UPDATE_DELAY_S, then
 * the same forecast again, fetched now. Choosing a city shows its name on the
 * fixture's forecast; Auto "finds" Berlin after SIM_LOOKUP_DELAY_S. In the
 * "loading" state the first forecast arrives after SIM_UPDATE_DELAY_S. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_cities.h"
#include "app_weather.h"
#include "gsp_sim_bridge.h"

#ifndef WEATHER_FIXTURE_DIR
#error "WEATHER_FIXTURE_DIR must name host/fixtures"
#endif

#define SIM_UPDATE_DELAY_S 2
#define SIM_LOOKUP_DELAY_S 2
#define SIM_STALE_AGE_S (2 * 60 * 60)
#define SIM_AUTO_CITY "Berlin"
#define FIXTURE_MAX 16384

/* The bridge ABI has no caller context. Keep only owned state here. */
static struct {
    app_weather_handle_t controller;
    app_weather_state_t state;
    app_forecast_t forecast;
    bool parsed;                /* the fixture parsed: a forecast can be shown */
    bool has_forecast;
    uint32_t generation;
    time_t fetched_at;
    time_t answer_at;           /* pending pretend update; 0 = none */
    app_weather_place_t place;
    time_t locate_at;           /* pending pretend Auto lookup; 0 = none */
    bool fahrenheit, auto_rotate, dim_screen;
} backend;

static bool load_fixture(const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.json", WEATHER_FIXTURE_DIR, name);
    FILE *file = fopen(path, "rb");
    if (!file) {
        fprintf(stderr, "weather_backend: cannot open %s\n", path);
        return false;
    }
    static char body[FIXTURE_MAX];
    const size_t len = fread(body, 1, sizeof(body), file);
    fclose(file);
    if (!app_forecast_parse(body, len, &backend.forecast)) {
        fprintf(stderr, "weather_backend: %s did not parse\n", path);
        return false;
    }
    fprintf(stderr, "weather_backend: fixture %s parsed (now %d.%d C, %s)\n", name,
            backend.forecast.now_temp / 10, abs(backend.forecast.now_temp % 10),
            app_forecast_sky_name(backend.forecast.now_sky));
    return true;
}

static void show_place_name(void)
{
    const app_cities_city_t *city = backend.place.automatic ? NULL
                                    : app_cities_get((size_t)backend.place.city);
    snprintf(backend.forecast.city, sizeof(backend.forecast.city), "%s",
             city ? city->name : backend.place.located);
    ++backend.generation;
}

static void deliver_forecast(void)
{
    backend.has_forecast = backend.parsed;
    backend.state = backend.parsed ? APP_WEATHER_READY : APP_WEATHER_FAILED;
    backend.fetched_at = time(NULL);
    show_place_name();
    fprintf(stderr, "weather_backend: forecast %s\n", backend.parsed ? "delivered" : "failed");
}

static void read_weather(void *ctx, app_weather_reading_t *out)
{
    (void)ctx;
    const time_t now = time(NULL);
    if (backend.locate_at && now >= backend.locate_at) {
        backend.locate_at = 0;
        backend.place.locating = false;
        snprintf(backend.place.located, sizeof(backend.place.located), "%s", SIM_AUTO_CITY);
        fprintf(stderr, "weather_backend: located %s\n", SIM_AUTO_CITY);
        if (backend.place.automatic) {
            show_place_name();
        }
    }
    if (backend.answer_at && now >= backend.answer_at) {
        backend.answer_at = 0;
        deliver_forecast();
    }
    out->state = backend.state;
    out->has_forecast = backend.has_forecast;
    out->forecast = backend.forecast;
    out->generation = backend.generation;
    out->age_s = backend.has_forecast ? (uint32_t)(now - backend.fetched_at) : 0;
}

static bool refresh(void *ctx)
{
    (void)ctx;
    if (backend.state == APP_WEATHER_NO_WIFI || backend.answer_at) {
        return false;
    }
    backend.state = APP_WEATHER_LOADING;
    backend.answer_at = time(NULL) + SIM_UPDATE_DELAY_S;
    fprintf(stderr, "weather_backend: update requested\n");
    return true;
}

static void place_get(void *ctx, app_weather_place_t *out)
{
    (void)ctx;
    *out = backend.place;
}

static bool place_set(void *ctx, int city)
{
    (void)ctx;
    if (city != -1 && !app_cities_get((size_t)city)) {
        return false;
    }
    backend.place.automatic = city == -1;
    backend.place.city = city;
    if (backend.place.automatic && backend.state != APP_WEATHER_NO_WIFI) {
        backend.place.locating = true;
        backend.locate_at = time(NULL) + SIM_LOOKUP_DELAY_S;
    }
    show_place_name();
    fprintf(stderr, "weather_backend: city set to %s\n",
            city == -1 ? "Auto" : app_cities_get((size_t)city)->name);
    return true;
}

static bool units_get(void *ctx)
{
    (void)ctx;
    return backend.fahrenheit;
}

static bool units_set(void *ctx, bool fahrenheit)
{
    (void)ctx;
    backend.fahrenheit = fahrenheit;
    fprintf(stderr, "weather_backend: units %s\n", fahrenheit ? "F" : "C");
    return true;
}

static bool rotate_get(void *ctx)
{
    (void)ctx;
    return backend.auto_rotate;
}

static bool rotate_set(void *ctx, bool enabled)
{
    (void)ctx;
    backend.auto_rotate = enabled;
    fprintf(stderr, "weather_backend: auto-rotate %s\n", enabled ? "on" : "off");
    return true;
}

static bool dim_get(void *ctx)
{
    (void)ctx;
    return backend.dim_screen;
}

static bool dim_set(void *ctx, bool enabled)
{
    (void)ctx;
    backend.dim_screen = enabled;
    fprintf(stderr, "weather_backend: dim screen %s\n", enabled ? "on" : "off");
    return true;
}

static bool env_is(const char *name, const char *value)
{
    const char *set = getenv(name);
    return set && strcmp(set, value) == 0;
}

static void configure_from_environment(void)
{
    const char *fixture = getenv("WEATHER_DOTS_SIM_FIXTURE");
    backend.parsed = load_fixture(fixture ? fixture : "berlin");
    backend.fahrenheit = env_is("WEATHER_DOTS_SIM_UNITS", "f");
    backend.auto_rotate = !env_is("WEATHER_DOTS_SIM_ROTATE", "off");
    backend.dim_screen = !env_is("WEATHER_DOTS_SIM_DIM", "off");
    /* Like the device after a restart: Auto, and the last place found is known. */
    backend.place.automatic = true;
    backend.place.city = -1;
    snprintf(backend.place.located, sizeof(backend.place.located), "%s", SIM_AUTO_CITY);

    if (env_is("WEATHER_DOTS_SIM_STATE", "no_wifi")) {
        backend.state = APP_WEATHER_NO_WIFI;
    } else if (env_is("WEATHER_DOTS_SIM_STATE", "failed")) {
        backend.state = APP_WEATHER_FAILED;
    } else if (env_is("WEATHER_DOTS_SIM_STATE", "loading")) {
        backend.state = APP_WEATHER_LOADING;
        backend.answer_at = time(NULL) + SIM_UPDATE_DELAY_S;
    } else {
        deliver_forecast();
        if (env_is("WEATHER_DOTS_SIM_STATE", "stale")) {
            backend.fetched_at -= SIM_STALE_AGE_S;
            backend.state = APP_WEATHER_FAILED;
        }
    }
}

esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    configure_from_environment();
    const app_weather_source_t source = {
        .read = read_weather, .refresh = refresh,
        .place_get = place_get, .place_set = place_set,
        .units_get = units_get, .units_set = units_set,
        .rotate_get = rotate_get, .rotate_set = rotate_set,
        .dim_get = dim_get, .dim_set = dim_set,
    };
    return app_weather_create(ui, &source, &backend.controller);
}

void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    (void)ui;
    app_weather_snapshot_t s;
    if (app_weather_read(backend.controller, &s) == ESP_GSP_OK) {
        fprintf(stderr, "weather_backend: state=%d generation=%u stale=%d fahrenheit=%d "
                "choosing_city=%d ticks=%u refresh_requests=%u place_changes=%u "
                "setting_changes=%u last_error=%d\n", (int)s.state, (unsigned)s.generation,
                (int)s.stale, (int)s.fahrenheit, (int)s.choosing_city, (unsigned)s.ticks,
                (unsigned)s.refresh_requests, (unsigned)s.place_changes,
                (unsigned)s.setting_changes, (int)s.last_error);
    }
    /* The bridge calls deinit after poll exits; no callbacks can use the state. */
    const esp_gsp_err_t err = app_weather_destroy(&backend.controller);
    if (err != ESP_GSP_OK) {
        fprintf(stderr, "weather_backend: cleanup failed (%d)\n", err);
    }
}
