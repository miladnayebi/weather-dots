// SPDX-License-Identifier: Apache-2.0
/* The city screen: "Auto" followed by the app_cities list (west to east),
 * stepped with the arrows or held to repeat; ✓ hands the choice to the
 * source's place_set callback. Runs only on the GSP UI loop. */

#include <stdio.h>
#include <string.h>

#include "app_cities.h"
#include "app_weather_priv.h"

#define CITY_AUTO (-1)
#define REPEAT_PERIOD_MS 120

/* Entries are Auto plus every city; selection runs -1 .. count-1 and wraps. */
static int entry_count(void)
{
    return (int)app_cities_count() + 1;
}

static void set_auto_style(struct app_weather *w, bool auto_style, bool force)
{
    if (!force && w->city.shown_auto_style == auto_style) {
        return;
    }
    weather_remember_error(w, gsp_weather_city_detail_auto_box_set_visible(w->ui, auto_style));
    weather_remember_error(w, gsp_weather_city_detail_box_set_visible(w->ui, !auto_style));
    w->city.shown_auto_style = auto_style;
}

static void show_selection(struct app_weather *w, bool force)
{
    char detail[TEXT_CACHE_LEN];
    const char *name = "Auto";
    const bool automatic = w->city.selection == CITY_AUTO;
    if (automatic) {
        app_weather_place_t place = { 0 };
        w->source.place_get(w->source.ctx, &place);
        if (place.locating) {
            snprintf(detail, sizeof(detail), "Locating");
        } else if (place.located[0]) {
            snprintf(detail, sizeof(detail), "Here: %s", place.located);
        } else {
            snprintf(detail, sizeof(detail), "Not found yet");
        }
    } else {
        const app_cities_city_t *city = app_cities_get((size_t)w->city.selection);
        name = city ? city->name : "?";
        snprintf(detail, sizeof(detail), "%s", city ? city->country : "");
    }
    if (force) {
        w->city.name.valid = w->city.detail.valid = false;
    }
    weather_set_text(w, &w->city.name, gsp_weather_city_name_set_text, name);
    set_auto_style(w, automatic, force);
    /* Both detail labels get the same text; only the visible one matters. */
    if (!w->city.detail.valid || strncmp(w->city.detail.text, detail,
                                         sizeof(w->city.detail.text)) != 0) {
        weather_remember_error(w, gsp_weather_city_detail_auto_set_text(w->ui, detail));
        weather_set_text(w, &w->city.detail, gsp_weather_city_detail_set_text, detail);
    }
}

static void close_city(struct app_weather *w)
{
    weather_city_stop_repeat(w);
    w->city.open = false;
    weather_remember_error(w, gsp_weather_city_view_set_visible(w->ui, false));
    weather_remember_error(w, gsp_weather_main_view_set_visible(w->ui, true));
}

void weather_city_open(struct app_weather *w)
{
    if (w->city.open) {
        return;
    }
    app_weather_place_t place = { 0 };
    w->source.place_get(w->source.ctx, &place);
    const bool known = !place.automatic && app_cities_get((size_t)place.city) != NULL;
    w->city.selection = known ? place.city : CITY_AUTO;
    w->city.open = true;
    show_selection(w, true);
    weather_remember_error(w, gsp_weather_main_view_set_visible(w->ui, false));
    weather_remember_error(w, gsp_weather_city_view_set_visible(w->ui, true));
}

void weather_city_step(struct app_weather *w, int step)
{
    if (!w->city.open) {
        return;
    }
    const int count = entry_count();
    /* The list reads top to bottom (Auto, then west to east): ▲ (+1) moves up.
     * Shift to 0..count-1, wrap, shift back so Auto is -1. */
    const int index = ((w->city.selection + 1 - step) % count + count) % count;
    w->city.selection = index - 1;
    show_selection(w, false);
}

static void repeat_tick(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    struct app_weather *w = ctx;
    weather_city_step(w, w->city.repeat_step);
}

void weather_city_hold(struct app_weather *w, int step)
{
    /* "long" suppresses the click, so step once now, then keep stepping. */
    weather_city_stop_repeat(w);
    weather_city_step(w, step);
    w->city.repeat_step = step;
    w->city.repeat_timer = esp_gsp_timer_create(w->ui, REPEAT_PERIOD_MS, repeat_tick, w);
    if (!w->city.repeat_timer) {
        weather_remember_error(w, ESP_GSP_ERR_NO_MEM);
    }
}

void weather_city_stop_repeat(struct app_weather *w)
{
    if (!w->city.repeat_timer) {
        return;
    }
    const esp_gsp_err_t err = esp_gsp_timer_delete(w->ui, w->city.repeat_timer);
    weather_remember_error(w, err);
    if (err == ESP_GSP_OK) {
        w->city.repeat_timer = NULL;
    }
}

void weather_city_refresh(struct app_weather *w)
{
    if (w->city.open && w->city.selection == CITY_AUTO) {
        show_selection(w, false);       /* "Locating" turns into the result */
    }
}

void weather_city_cancel(struct app_weather *w)
{
    if (w->city.open) {
        close_city(w);
    }
}

void weather_city_confirm(struct app_weather *w)
{
    if (!w->city.open) {
        return;
    }
    if (w->source.place_set(w->source.ctx, w->city.selection)) {
        ++w->place_changes;
    } else {
        weather_remember_error(w, ESP_GSP_ERR_INVALID_ARG);
    }
    close_city(w);
    weather_refresh_now(w, false);
}
