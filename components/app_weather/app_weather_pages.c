// SPDX-License-Identifier: Apache-2.0
/* The Next 12 hours page (a 12 x 10 dot matrix of temperatures and a 12 x 5
 * rain-chance matrix) and the 4 days page (name, icon, low, range bar, high).
 * Runs only on the GSP UI loop. */

#include <stdio.h>

#include "app_weather_priv.h"

#define RAIN_PERCENT_PER_DOT 20         /* 5 dots = 100 % */
#define MIN_TEMP_SPAN (WEATHER_TEMP_ROWS - 1)   /* at least one degree per row */

static const char *const WEEKDAYS[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

/* --- Next 12 hours ------------------------------------------------------- */

static void show_hours(struct app_weather *w, const app_forecast_t *f)
{
    int degrees[WEATHER_HOURS];
    int lo = 0, hi = 0;
    for (int c = 0; c < WEATHER_HOURS; ++c) {
        degrees[c] = weather_degrees(w, f->hour_temp[c]);
        if (c == 0 || degrees[c] < lo) {
            lo = degrees[c];
        }
        if (c == 0 || degrees[c] > hi) {
            hi = degrees[c];
        }
    }
    /* A flat day still spreads over the rows: widen around the middle. */
    if (hi - lo < MIN_TEMP_SPAN) {
        const int grow = MIN_TEMP_SPAN - (hi - lo);
        lo -= grow / 2;
        hi = lo + MIN_TEMP_SPAN;
    }
    const int span = hi - lo;
    for (int c = 0; c < WEATHER_HOURS; ++c) {
        /* Row 0 is the top (hi); round to the nearest row. */
        const int row = (2 * (hi - degrees[c]) * (WEATHER_TEMP_ROWS - 1) + span) / (2 * span);
        for (int r = 0; r < WEATHER_TEMP_ROWS; ++r) {
            const int i = r * WEATHER_HOURS + c;
            const uint32_t color = r != row ? COLOR_DOT_IDLE
                                   : c == 0 ? COLOR_ORANGE : COLOR_WHITE;
            weather_set_color(w, &w->temp[i], TEMP_SET[i], color);
        }
        const int lit = (f->hour_rain[c] + RAIN_PERCENT_PER_DOT / 2) / RAIN_PERCENT_PER_DOT;
        for (int r = 0; r < WEATHER_RAIN_ROWS; ++r) {
            const int i = r * WEATHER_HOURS + c;
            const bool on = WEATHER_RAIN_ROWS - 1 - r < lit;   /* fill from the bottom */
            weather_set_color(w, &w->rain[i], RAIN_SET[i], on ? COLOR_ORANGE : COLOR_DOT_IDLE);
        }
    }
    char text[TEXT_CACHE_LEN];
    snprintf(text, sizeof(text), "%d" DEGREE, hi);
    weather_remember_error(w, gsp_weather_hours_hi_set_text(w->ui, text));
    snprintf(text, sizeof(text), "%d" DEGREE, lo);
    weather_remember_error(w, gsp_weather_hours_lo_set_text(w->ui, text));
    for (int k = 0; k < WEATHER_HOUR_LABELS; ++k) {
        snprintf(text, sizeof(text), "%02d",
                 (f->first_hour + k * WEATHER_HOUR_LABEL_STEP) % 24);
        weather_remember_error(w, HOUR_LABEL_SET[k](w->ui, text));
    }
}

/* --- 4 days -------------------------------------------------------------- */

static void show_days(struct app_weather *w, const app_forecast_t *f)
{
    int lo = 0, hi = 0;
    for (int d = 0; d < WEATHER_DAYS; ++d) {
        const int min = weather_degrees(w, f->day_min[d]);
        const int max = weather_degrees(w, f->day_max[d]);
        if (d == 0 || min < lo) {
            lo = min;
        }
        if (d == 0 || max > hi) {
            hi = max;
        }
    }
    if (hi == lo) {
        ++hi;
    }
    /* Dot k stands for lo + k * step; scaled by 2 * (dots - 1) to stay integer. */
    const int steps = WEATHER_DAY_BAR_DOTS - 1;
    for (int d = 0; d < WEATHER_DAYS; ++d) {
        char text[TEXT_CACHE_LEN];
        const int min = weather_degrees(w, f->day_min[d]);
        const int max = weather_degrees(w, f->day_max[d]);
        const uint32_t lit = d == 0 ? COLOR_ORANGE : COLOR_WHITE;
        for (int k = 0; k < WEATHER_DAY_BAR_DOTS; ++k) {
            const int value2 = 2 * lo * steps + 2 * k * (hi - lo);   /* 2 * steps * value */
            const bool on = value2 + (hi - lo) >= 2 * min * steps &&
                            value2 - (hi - lo) <= 2 * max * steps;
            const int i = d * WEATHER_DAY_BAR_DOTS + k;
            weather_set_color(w, &w->bars[i], DAY_BAR_SET[i], on ? lit : COLOR_DOT_IDLE);
        }
        const char *white, *orange;
        weather_icon_glyphs(f->day_sky[d], true, &white, &orange);
        weather_remember_error(w, DAY_ICON_W_SET[d](w->ui, white));
        weather_remember_error(w, DAY_ICON_O_SET[d](w->ui, orange));
        weather_remember_error(w, DAY_NAME_SET[d](w->ui, WEEKDAYS[f->day_weekday[d] % 7]));
        snprintf(text, sizeof(text), "%d" DEGREE, min);
        weather_remember_error(w, DAY_MIN_SET[d](w->ui, text));
        snprintf(text, sizeof(text), "%d" DEGREE, max);
        weather_remember_error(w, DAY_MAX_SET[d](w->ui, text));
    }
}

void weather_pages_show(struct app_weather *w, const app_forecast_t *f)
{
    show_hours(w, f);
    show_days(w, f);
}

void weather_pages_clear(struct app_weather *w)
{
    for (int i = 0; i < WEATHER_TEMP_ROWS * WEATHER_HOURS; ++i) {
        weather_set_color(w, &w->temp[i], TEMP_SET[i], COLOR_DOT_IDLE);
    }
    for (int i = 0; i < WEATHER_RAIN_ROWS * WEATHER_HOURS; ++i) {
        weather_set_color(w, &w->rain[i], RAIN_SET[i], COLOR_DOT_IDLE);
    }
    for (int i = 0; i < WEATHER_DAYS * WEATHER_DAY_BAR_DOTS; ++i) {
        weather_set_color(w, &w->bars[i], DAY_BAR_SET[i], COLOR_DOT_IDLE);
    }
    weather_remember_error(w, gsp_weather_hours_hi_set_text(w->ui, "--"));
    weather_remember_error(w, gsp_weather_hours_lo_set_text(w->ui, "--"));
    for (int k = 0; k < WEATHER_HOUR_LABELS; ++k) {
        weather_remember_error(w, HOUR_LABEL_SET[k](w->ui, "--"));
    }
    for (int d = 0; d < WEATHER_DAYS; ++d) {
        weather_remember_error(w, DAY_ICON_W_SET[d](w->ui, " "));
        weather_remember_error(w, DAY_ICON_O_SET[d](w->ui, " "));
        weather_remember_error(w, DAY_NAME_SET[d](w->ui, "---"));
        weather_remember_error(w, DAY_MIN_SET[d](w->ui, "-"));
        weather_remember_error(w, DAY_MAX_SET[d](w->ui, "-"));
    }
}
