// SPDX-License-Identifier: Apache-2.0
/* The Settings drawer: Fahrenheit, Auto-rotate and Dim screen switches. The
 * drawer opens and closes in the scene (pull from the bottom edge, ✓ closes);
 * this file keeps the switches in step with the source. Runs on the UI loop. */

#include "app_weather_priv.h"

typedef esp_gsp_err_t (*visible_fn)(esp_gsp_handle_t, bool);

/* A switch row: the on/off icon and caption pairs. The scene starts with "on". */
typedef struct {
    visible_fn on, on_caption, off, off_caption;
} switch_row_t;

static const switch_row_t UNITS = {
    gsp_weather_units_on_set_visible, gsp_weather_units_on_caption_set_visible,
    gsp_weather_units_off_set_visible, gsp_weather_units_off_caption_set_visible,
};
static const switch_row_t ROTATE = {
    gsp_weather_rotate_on_set_visible, gsp_weather_rotate_on_caption_set_visible,
    gsp_weather_rotate_off_set_visible, gsp_weather_rotate_off_caption_set_visible,
};
static const switch_row_t DIM = {
    gsp_weather_dim_on_set_visible, gsp_weather_dim_on_caption_set_visible,
    gsp_weather_dim_off_set_visible, gsp_weather_dim_off_caption_set_visible,
};

static void show_switch(struct app_weather *w, const switch_row_t *row, bool on)
{
    weather_remember_error(w, row->on(w->ui, on));
    weather_remember_error(w, row->on_caption(w->ui, on));
    weather_remember_error(w, row->off(w->ui, !on));
    weather_remember_error(w, row->off_caption(w->ui, !on));
}

void weather_settings_init(struct app_weather *w)
{
    w->fahrenheit = w->source.units_get(w->source.ctx);
    w->auto_rotate = w->source.rotate_get(w->source.ctx);
    w->dim_screen = w->source.dim_get(w->source.ctx);
    show_switch(w, &UNITS, w->fahrenheit);
    show_switch(w, &ROTATE, w->auto_rotate);
    show_switch(w, &DIM, w->dim_screen);
}

/* A refused change keeps the switch showing the setting still in force. */
static bool toggle(struct app_weather *w, const switch_row_t *row, bool *shown,
                   bool (*set)(void *ctx, bool value))
{
    const bool wanted = !*shown;
    if (!set(w->source.ctx, wanted)) {
        weather_remember_error(w, ESP_GSP_ERR_INVALID_ARG);
        return false;
    }
    ++w->setting_changes;
    *shown = wanted;
    show_switch(w, row, wanted);
    return true;
}

void weather_settings_toggle_units(struct app_weather *w)
{
    if (toggle(w, &UNITS, &w->fahrenheit, w->source.units_set)) {
        weather_refresh_now(w, false);  /* every temperature changes */
    }
}

void weather_settings_toggle_rotate(struct app_weather *w)
{
    toggle(w, &ROTATE, &w->auto_rotate, w->source.rotate_set);
}

void weather_settings_toggle_dim(struct app_weather *w)
{
    toggle(w, &DIM, &w->dim_screen, w->source.dim_set);
}
