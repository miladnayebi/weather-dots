// SPDX-License-Identifier: Apache-2.0
/* Private to app_weather: shared by app_weather.c (Now page, events),
 * app_weather_pages.c (Next 12 hours and 4 days pages), app_weather_city.c
 * (city screen) and app_weather_settings.c (Settings drawer). Never included
 * outside this component. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app_weather.h"
#include "weather_tables.h"

#define COLOR_WHITE 0xFFFFFFu
#define COLOR_ORANGE 0xFF4C00u          /* brand orange, RGB (255, 76, 0) */
#define COLOR_GREY 0x6E6E6Eu            /* ring: rain possible */
#define COLOR_DOT_IDLE 0x282828u        /* scene default for every dot */
#define TEXT_CACHE_LEN 24               /* longest label text plus NUL */
#define DEGREE "\xC2\xB0"               /* UTF-8 degree sign */

/* What a text label currently shows; setters run only when it changes. */
typedef struct {
    char text[TEXT_CACHE_LEN];
    bool valid;
} text_cache_t;

/* What the pages were last drawn from; a redraw runs when any part differs. */
typedef struct {
    bool drawn;
    app_weather_state_t state;
    bool has_forecast;
    uint32_t generation;
    bool stale;
    bool updating;                      /* fetching while a forecast is shown */
    bool fahrenheit;
    char city[APP_FORECAST_CITY_LEN];
} weather_drawn_t;

/* City screen. selection -1 is Auto, otherwise an app_cities index. */
typedef struct {
    bool open;
    int selection;
    void *repeat_timer;                 /* hold-to-repeat, NULL when idle */
    int repeat_step;
    text_cache_t name;
    text_cache_t detail;
    bool shown_auto_style;
} weather_city_t;

struct app_weather {
    esp_gsp_handle_t ui;
    app_weather_source_t source;
    void *refresh_timer;
    weather_drawn_t drawn;
    uint32_t ring[WEATHER_RING_DOTS];   /* colors shown, like the scene's */
    uint32_t temp[WEATHER_TEMP_ROWS * WEATHER_HOURS];
    uint32_t rain[WEATHER_RAIN_ROWS * WEATHER_HOURS];
    uint32_t bars[WEATHER_DAYS * WEATHER_DAY_BAR_DOTS];
    bool note_hot;                      /* orange note box visible */
    text_cache_t note_hot_text;         /* orange and grey note labels */
    text_cache_t note_text;
    weather_city_t city;
    bool fahrenheit;                    /* Settings switches as shown */
    bool auto_rotate;
    bool dim_screen;
    uint32_t ticks;
    uint32_t refresh_requests;
    uint32_t place_changes;
    uint32_t setting_changes;
    esp_gsp_err_t last_error;
};

void weather_remember_error(struct app_weather *w, esp_gsp_err_t err);
void weather_set_text(struct app_weather *w, text_cache_t *cache, weather_text_fn setter,
                      const char *text);
void weather_set_color(struct app_weather *w, uint32_t *cache, weather_color_fn setter,
                       uint32_t color);

/* A temperature in tenths of a degree C, in the units shown, rounded. */
int weather_degrees(const struct app_weather *w, int16_t tenths_c);

/* The icon's white and orange glyphs (UTF-8, " " for none) for a sky. */
void weather_icon_glyphs(app_sky_t sky, bool is_day, const char **white, const char **orange);

/* Redraw every page from the source now (also after a setting changes). */
void weather_refresh_now(struct app_weather *w, bool force);

/* Next 12 hours and 4 days pages (app_weather_pages.c). */
void weather_pages_show(struct app_weather *w, const app_forecast_t *f);
void weather_pages_clear(struct app_weather *w);

/* City screen (app_weather_city.c). All run on the UI loop. */
void weather_city_open(struct app_weather *w);
void weather_city_step(struct app_weather *w, int step);
void weather_city_hold(struct app_weather *w, int step);
void weather_city_stop_repeat(struct app_weather *w);
void weather_city_refresh(struct app_weather *w);   /* Auto lookup may finish while open */
void weather_city_cancel(struct app_weather *w);
void weather_city_confirm(struct app_weather *w);

/* Settings drawer (app_weather_settings.c). All run on the UI loop. */
void weather_settings_init(struct app_weather *w);
void weather_settings_toggle_units(struct app_weather *w);
void weather_settings_toggle_rotate(struct app_weather *w);
void weather_settings_toggle_dim(struct app_weather *w);
