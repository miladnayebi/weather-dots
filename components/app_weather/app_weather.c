// SPDX-License-Identifier: Apache-2.0

#include "app_weather.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_weather_priv.h"

/* The source is polled twice a second; the pages redraw only when what they
 * show changes (a new forecast, units, staleness or service state). */
#define REFRESH_PERIOD_MS 500
#define RAIN_LIKELY_PERCENT 50
#define RAIN_POSSIBLE_PERCENT 20
#define DOTS_PER_HOUR (WEATHER_RING_DOTS / 12)
#define MINUTES_PER_HOUR 60

/* Private-use glyphs of MosaicoDots (see tools/dotfont/make_dotfont.py). */
#define GLYPH_NONE " "
#define GLYPH_SUN "\xEE\x80\x90"            /* U+E010, orange */
#define GLYPH_MOON "\xEE\x80\x91"           /* U+E011, white */
#define GLYPH_CLOUD "\xEE\x80\x92"          /* U+E012, white */
#define GLYPH_CLOUD_HIGH "\xEE\x80\x93"     /* U+E013, white, above falling weather */
#define GLYPH_SUN_PEEK "\xEE\x80\x94"       /* U+E014, orange, behind CLOUD_PART */
#define GLYPH_CLOUD_PART "\xEE\x80\x95"     /* U+E015, white */
#define GLYPH_MOON_CLOUD "\xEE\x80\x96"     /* U+E016, white */
#define GLYPH_FOG "\xEE\x80\x97"            /* U+E017, white */
#define GLYPH_DRIZZLE "\xEE\x80\x98"        /* U+E018, orange */
#define GLYPH_RAIN "\xEE\x80\x99"           /* U+E019, orange */
#define GLYPH_SNOW "\xEE\x80\x9A"           /* U+E01A, white, cloud included */
#define GLYPH_BOLT "\xEE\x80\x9B"           /* U+E01B, orange */

/* --- shared helpers ------------------------------------------------------ */

void weather_remember_error(struct app_weather *w, esp_gsp_err_t err)
{
    if (err != ESP_GSP_OK) {
        w->last_error = err;
    }
}

void weather_set_text(struct app_weather *w, text_cache_t *cache, weather_text_fn setter,
                      const char *text)
{
    if (cache && cache->valid && strncmp(cache->text, text, sizeof(cache->text)) == 0) {
        return;
    }
    const esp_gsp_err_t err = setter(w->ui, text);
    weather_remember_error(w, err);
    if (cache) {
        cache->valid = err == ESP_GSP_OK;
        snprintf(cache->text, sizeof(cache->text), "%s", text);
    }
}

void weather_set_color(struct app_weather *w, uint32_t *cache, weather_color_fn setter,
                       uint32_t color)
{
    if (*cache == color) {
        return;
    }
    const esp_gsp_err_t err = setter(w->ui, color);
    weather_remember_error(w, err);
    if (err == ESP_GSP_OK) {
        *cache = color;
    }
}

int weather_degrees(const struct app_weather *w, int16_t tenths_c)
{
    const double c = tenths_c / 10.0;
    return (int)lround(w->fahrenheit ? c * 9.0 / 5.0 + 32.0 : c);
}

void weather_icon_glyphs(app_sky_t sky, bool is_day, const char **white, const char **orange)
{
    *white = GLYPH_NONE;
    *orange = GLYPH_NONE;
    switch (sky) {
    case APP_SKY_CLEAR:
    case APP_SKY_MOSTLY_CLEAR:
        if (is_day) {
            *orange = GLYPH_SUN;
        } else {
            *white = GLYPH_MOON;
        }
        break;
    case APP_SKY_PARTLY_CLOUDY:
        if (is_day) {
            *white = GLYPH_CLOUD_PART;
            *orange = GLYPH_SUN_PEEK;
        } else {
            *white = GLYPH_MOON_CLOUD;
        }
        break;
    case APP_SKY_FOG:
        *white = GLYPH_FOG;
        break;
    case APP_SKY_DRIZZLE:
        *white = GLYPH_CLOUD_HIGH;
        *orange = GLYPH_DRIZZLE;
        break;
    case APP_SKY_RAIN:
    case APP_SKY_FREEZING_RAIN:
    case APP_SKY_SHOWERS:
        *white = GLYPH_CLOUD_HIGH;
        *orange = GLYPH_RAIN;
        break;
    case APP_SKY_SNOW:
        *white = GLYPH_SNOW;
        break;
    case APP_SKY_THUNDER:
        *white = GLYPH_CLOUD_HIGH;
        *orange = GLYPH_BOLT;
        break;
    default:
        *white = GLYPH_CLOUD;
        break;
    }
}

/* --- Now page ------------------------------------------------------------ */

/* One word for falling weather in the note, e.g. "Snow 21:00". */
static const char *wet_word(app_sky_t sky)
{
    switch (sky) {
    case APP_SKY_DRIZZLE: return "Drizzle";
    case APP_SKY_SHOWERS: return "Showers";
    case APP_SKY_SNOW: return "Snow";
    case APP_SKY_THUNDER: return "Storms";
    default: return "Rain";
    }
}

static void show_note(struct app_weather *w, bool hot, const char *text)
{
    if (hot != w->note_hot) {
        weather_remember_error(w, gsp_weather_now_note_hot_box_set_visible(w->ui, hot));
        weather_remember_error(w, gsp_weather_now_note_box_set_visible(w->ui, !hot));
        w->note_hot = hot;
    }
    weather_set_text(w, hot ? &w->note_hot_text : &w->note_text,
                     hot ? gsp_weather_now_note_hot_set_text : gsp_weather_now_note_set_text,
                     text);
}

/* The rain note: falling now, the first likely hour, or dry for 12 hours. */
static void show_rain_note(struct app_weather *w, const app_forecast_t *f)
{
    char text[TEXT_CACHE_LEN];
    if (app_forecast_sky_is_wet(f->now_sky)) {
        snprintf(text, sizeof(text), "%s now", wet_word(f->now_sky));
        show_note(w, true, text);
        return;
    }
    for (int k = 1; k < APP_FORECAST_HOURS; ++k) {
        if (f->hour_rain[k] >= RAIN_LIKELY_PERCENT) {
            const app_sky_t sky = app_forecast_sky_is_wet(f->hour_sky[k]) ? f->hour_sky[k]
                                  : APP_SKY_RAIN;
            snprintf(text, sizeof(text), "%s %02d:00", wet_word(sky),
                     (f->first_hour + k) % 24);
            show_note(w, true, text);
            return;
        }
    }
    show_note(w, false, "Dry next 12 h");
}

/* Ring = a clock face for the next 12 hours: each hour's five dots are orange
 * where rain is likely, grey where possible; one white dot marks now. */
static void show_ring(struct app_weather *w, const app_forecast_t *f)
{
    const int now_dot = ((f->now_hour % 12) * DOTS_PER_HOUR +
                         (f->now_minute * DOTS_PER_HOUR + MINUTES_PER_HOUR / 2) /
                         MINUTES_PER_HOUR) % WEATHER_RING_DOTS;
    for (int i = 0; i < WEATHER_RING_DOTS; ++i) {
        const int face_hour = i / DOTS_PER_HOUR;
        const int k = (face_hour - f->first_hour % 12 + 12) % 12;
        const uint8_t rain = f->hour_rain[k];
        uint32_t color = rain >= RAIN_LIKELY_PERCENT ? COLOR_ORANGE
                         : rain >= RAIN_POSSIBLE_PERCENT ? COLOR_GREY : COLOR_DOT_IDLE;
        if (i == now_dot) {
            color = COLOR_WHITE;
        }
        weather_set_color(w, &w->ring[i], RING_SET[i], color);
    }
}

static void clear_ring(struct app_weather *w)
{
    for (int i = 0; i < WEATHER_RING_DOTS; ++i) {
        weather_set_color(w, &w->ring[i], RING_SET[i], COLOR_DOT_IDLE);
    }
}

static void set_icon(struct app_weather *w, const char *white, const char *orange)
{
    weather_remember_error(w, gsp_weather_now_icon_w_set_text(w->ui, white));
    weather_remember_error(w, gsp_weather_now_icon_o_set_text(w->ui, orange));
}

static void show_icon(struct app_weather *w, app_sky_t sky, bool is_day)
{
    const char *white, *orange;
    weather_icon_glyphs(sky, is_day, &white, &orange);
    set_icon(w, white, orange);
}

static void show_forecast(struct app_weather *w, const app_forecast_t *f, bool stale,
                          bool updating)
{
    char text[TEXT_CACHE_LEN];
    weather_remember_error(w, gsp_weather_city_set_text(w->ui, f->city[0] ? f->city : "Weather"));
    show_icon(w, f->now_sky, f->now_is_day);
    snprintf(text, sizeof(text), "%d" DEGREE, weather_degrees(w, f->now_temp));
    weather_remember_error(w, gsp_weather_now_temp_set_text(w->ui, text));
    weather_remember_error(w, gsp_weather_now_sky_set_text(w->ui,
                                                           app_forecast_sky_name(f->now_sky)));
    snprintf(text, sizeof(text), "H %d" DEGREE "  L %d" DEGREE,
             weather_degrees(w, f->day_max[0]), weather_degrees(w, f->day_min[0]));
    weather_remember_error(w, gsp_weather_now_range_set_text(w->ui, text));
    if (updating) {
        show_note(w, false, "Updating");
    } else if (stale) {
        snprintf(text, sizeof(text), "Updated %02d:%02d", f->now_hour, f->now_minute);
        show_note(w, false, text);
    } else {
        show_rain_note(w, f);
    }
    show_ring(w, f);
    weather_pages_show(w, f);
}

static void show_status(struct app_weather *w, app_weather_state_t state, const char *city)
{
    static const char *const MESSAGE[][2] = {
        [APP_WEATHER_NO_WIFI] = { "No Wi-Fi", "Set up in Vibe Mode" },
        [APP_WEATHER_LOADING] = { "Loading", "Getting forecast" },
        [APP_WEATHER_FAILED] = { "No forecast", "Trying again soon" },
        [APP_WEATHER_READY] = { "Loading", "Getting forecast" },
    };
    const unsigned i = state <= APP_WEATHER_READY ? (unsigned)state : APP_WEATHER_LOADING;
    weather_remember_error(w, gsp_weather_city_set_text(w->ui, city[0] ? city : "Weather"));
    set_icon(w, GLYPH_NONE, GLYPH_NONE);
    weather_remember_error(w, gsp_weather_now_temp_set_text(w->ui, "--"));
    weather_remember_error(w, gsp_weather_now_sky_set_text(w->ui, MESSAGE[i][0]));
    weather_remember_error(w, gsp_weather_now_range_set_text(w->ui, MESSAGE[i][1]));
    show_note(w, false, " ");
    clear_ring(w);
    weather_pages_clear(w);
}

void weather_refresh_now(struct app_weather *w, bool force)
{
    app_weather_reading_t reading = { .state = APP_WEATHER_LOADING };
    w->source.read(w->source.ctx, &reading);
    weather_drawn_t want = {
        .drawn = true, .state = reading.state, .has_forecast = reading.has_forecast,
        .generation = reading.has_forecast ? reading.generation : 0,
        .stale = reading.has_forecast && (reading.age_s >= APP_WEATHER_STALE_S ||
                                          reading.state == APP_WEATHER_NO_WIFI),
        .updating = reading.has_forecast && reading.state == APP_WEATHER_LOADING,
        .fahrenheit = w->fahrenheit,
    };
    if (!reading.has_forecast) {
        app_weather_place_t place = { 0 };
        w->source.place_get(w->source.ctx, &place);
        snprintf(want.city, sizeof(want.city), "%s", place.located);
    }
    /* With a forecast the state matters only through staleness. */
    if (reading.has_forecast) {
        want.state = w->drawn.drawn && w->drawn.has_forecast ? w->drawn.state : reading.state;
    }
    if (!force && memcmp(&want, &w->drawn, sizeof(want)) == 0) {
        return;
    }
    if (force) {
        w->note_text.valid = w->note_hot_text.valid = false;
    }
    if (reading.has_forecast) {
        show_forecast(w, &reading.forecast, want.stale, want.updating);
    } else {
        show_status(w, reading.state, want.city);
    }
    w->drawn = want;
}

/* --- lifecycle and events ------------------------------------------------ */

static void tick(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    struct app_weather *w = ctx;
    ++w->ticks;
    weather_refresh_now(w, false);
    weather_city_refresh(w);
}

static void on_event(esp_gsp_handle_t ui, const esp_gsp_event_t *event, void *ctx)
{
    (void)ui;
    struct app_weather *w = ctx;
    if (gsp_weather_event_is_refresh(event)) {
        if (w->source.refresh(w->source.ctx)) {
            ++w->refresh_requests;
        }
    } else if (gsp_weather_event_is_open_city(event)) {
        weather_city_open(w);
    } else if (gsp_weather_event_is_city_step(event)) {
        weather_city_step(w, event->arg ? 1 : -1);
    } else if (gsp_weather_event_is_city_hold(event)) {
        weather_city_hold(w, event->arg ? 1 : -1);
    } else if (gsp_weather_event_is_city_stop(event)) {
        weather_city_stop_repeat(w);
    } else if (gsp_weather_event_is_city_cancel(event)) {
        weather_city_cancel(w);
    } else if (gsp_weather_event_is_city_ok(event)) {
        weather_city_confirm(w);
    } else if (gsp_weather_event_is_units_toggle(event)) {
        weather_settings_toggle_units(w);
    } else if (gsp_weather_event_is_rotate_toggle(event)) {
        weather_settings_toggle_rotate(w);
    } else if (gsp_weather_event_is_dim_toggle(event)) {
        weather_settings_toggle_dim(w);
    }
}

static void reset_caches(struct app_weather *w)
{
    /* Every dot starts idle in the scene. */
    for (size_t i = 0; i < WEATHER_RING_DOTS; ++i) {
        w->ring[i] = COLOR_DOT_IDLE;
    }
    for (size_t i = 0; i < sizeof(w->temp) / sizeof(w->temp[0]); ++i) {
        w->temp[i] = COLOR_DOT_IDLE;
    }
    for (size_t i = 0; i < sizeof(w->rain) / sizeof(w->rain[0]); ++i) {
        w->rain[i] = COLOR_DOT_IDLE;
    }
    for (size_t i = 0; i < sizeof(w->bars) / sizeof(w->bars[0]); ++i) {
        w->bars[i] = COLOR_DOT_IDLE;
    }
}

esp_gsp_err_t app_weather_create(esp_gsp_handle_t ui, const app_weather_source_t *source,
                                 app_weather_handle_t *out_handle)
{
    if (!out_handle) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    *out_handle = NULL;
    if (!ui || !source || !source->read || !source->refresh || !source->place_get ||
            !source->place_set || !source->units_get || !source->units_set ||
            !source->rotate_get || !source->rotate_set || !source->dim_get || !source->dim_set) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    struct app_weather *w = calloc(1, sizeof(*w));
    if (!w) {
        return ESP_GSP_ERR_NO_MEM;
    }
    w->ui = ui;
    w->source = *source;
    reset_caches(w);
    w->note_hot = true;                 /* scene default: orange note box visible */
    weather_settings_init(w);
    weather_refresh_now(w, true);
    w->refresh_timer = esp_gsp_timer_create(ui, REFRESH_PERIOD_MS, tick, w);
    if (!w->refresh_timer) {
        free(w);
        return ESP_GSP_ERR_NO_MEM;
    }
    /* Publish only a fully initialized context; dispatch may start now. */
    const esp_gsp_err_t err = esp_gsp_on_event(ui, on_event, w);
    if (err != ESP_GSP_OK) {
        esp_gsp_timer_delete(ui, w->refresh_timer);
        free(w);
        return err;
    }
    *out_handle = w;
    return ESP_GSP_OK;
}

esp_gsp_err_t app_weather_read(app_weather_handle_t handle, app_weather_snapshot_t *out_snapshot)
{
    if (!handle || !out_snapshot) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    *out_snapshot = (app_weather_snapshot_t) {
        .state = handle->drawn.state,
        .generation = handle->drawn.generation,
        .stale = handle->drawn.stale,
        .fahrenheit = handle->fahrenheit,
        .choosing_city = handle->city.open,
        .ticks = handle->ticks,
        .refresh_requests = handle->refresh_requests,
        .place_changes = handle->place_changes,
        .setting_changes = handle->setting_changes,
        .last_error = handle->last_error,
    };
    return ESP_GSP_OK;
}

esp_gsp_err_t app_weather_destroy(app_weather_handle_t *handle)
{
    if (!handle) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    struct app_weather *w = *handle;
    if (!w) {
        return ESP_GSP_OK;
    }
    esp_gsp_err_t err = esp_gsp_on_event(w->ui, NULL, NULL);
    if (err != ESP_GSP_OK) {
        return err;
    }
    weather_city_stop_repeat(w);
    if (w->city.repeat_timer) {
        return w->last_error;
    }
    if (w->refresh_timer) {
        err = esp_gsp_timer_delete(w->ui, w->refresh_timer);
        if (err != ESP_GSP_OK) {
            return err;
        }
        w->refresh_timer = NULL;
    }
    free(w);
    *handle = NULL;
    return ESP_GSP_OK;
}
