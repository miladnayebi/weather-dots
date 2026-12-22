// SPDX-License-Identifier: Apache-2.0
#include "app_forecast.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"

#define TEMP_MIN_TENTHS (-900)          /* -90.0 C */
#define TEMP_MAX_TENTHS 600             /* +60.0 C */
#define PERCENT_MAX 100
#define DROPPED '?'                     /* marks a character to leave out */

/* --- weather codes ------------------------------------------------------ */

app_sky_t app_forecast_sky(int code)
{
    switch (code) {
    case 0: return APP_SKY_CLEAR;
    case 1: return APP_SKY_MOSTLY_CLEAR;
    case 2: return APP_SKY_PARTLY_CLOUDY;
    case 3: return APP_SKY_OVERCAST;
    case 45: case 48: return APP_SKY_FOG;
    case 51: case 53: case 55: case 56: case 57: return APP_SKY_DRIZZLE;
    case 61: case 63: case 65: return APP_SKY_RAIN;
    case 66: case 67: return APP_SKY_FREEZING_RAIN;
    case 80: case 81: case 82: return APP_SKY_SHOWERS;
    case 71: case 73: case 75: case 77: case 85: case 86: return APP_SKY_SNOW;
    case 95: case 96: case 99: return APP_SKY_THUNDER;
    default: return APP_SKY_OVERCAST;
    }
}

bool app_forecast_sky_is_wet(app_sky_t sky)
{
    return sky >= APP_SKY_DRIZZLE && sky < APP_SKY_COUNT;
}

const char *app_forecast_sky_name(app_sky_t sky)
{
    static const char *const NAMES[APP_SKY_COUNT] = {
        [APP_SKY_CLEAR] = "Clear",
        [APP_SKY_MOSTLY_CLEAR] = "Mostly clear",
        [APP_SKY_PARTLY_CLOUDY] = "Partly cloudy",
        [APP_SKY_OVERCAST] = "Overcast",
        [APP_SKY_FOG] = "Fog",
        [APP_SKY_DRIZZLE] = "Drizzle",
        [APP_SKY_RAIN] = "Rain",
        [APP_SKY_FREEZING_RAIN] = "Freezing rain",
        [APP_SKY_SHOWERS] = "Showers",
        [APP_SKY_SNOW] = "Snow",
        [APP_SKY_THUNDER] = "Thunderstorm",
    };
    return sky < APP_SKY_COUNT ? NAMES[sky] : NAMES[APP_SKY_OVERCAST];
}

/* --- small parsers ------------------------------------------------------ */

static bool get_number(const cJSON *item, double lo, double hi, double *out)
{
    if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble) ||
            item->valuedouble < lo || item->valuedouble > hi) {
        return false;
    }
    *out = item->valuedouble;
    return true;
}

static bool get_temp(const cJSON *item, int16_t *out)
{
    double c;
    if (!get_number(item, TEMP_MIN_TENTHS / 10.0, TEMP_MAX_TENTHS / 10.0, &c)) {
        return false;
    }
    *out = (int16_t)lround(c * 10.0);
    return true;
}

/* A missing code (null) is drawn as overcast rather than failing the reply. */
static app_sky_t get_sky(const cJSON *item)
{
    double code;
    return get_number(item, 0, 99, &code) ? app_forecast_sky((int)code) : APP_SKY_OVERCAST;
}

static bool two_digits(const char *s, int lo, int hi, int *out)
{
    if (s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9') {
        return false;
    }
    *out = (s[0] - '0') * 10 + (s[1] - '0');
    return *out >= lo && *out <= hi;
}

/* "YYYY-MM-DDTHH:MM" -> hour and minute. */
static bool get_clock(const cJSON *item, uint8_t *hour, uint8_t *minute)
{
    if (!cJSON_IsString(item) || strlen(item->valuestring) < 16 ||
            item->valuestring[10] != 'T' || item->valuestring[13] != ':') {
        return false;
    }
    int h, m;
    if (!two_digits(item->valuestring + 11, 0, 23, &h) ||
            !two_digits(item->valuestring + 14, 0, 59, &m)) {
        return false;
    }
    *hour = (uint8_t)h;
    *minute = (uint8_t)m;
    return true;
}

/* "YYYY-MM-DD" -> 0 = Sunday .. 6 (Sakamoto's method). */
static bool get_weekday(const cJSON *item, uint8_t *out)
{
    static const int T[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    int y, m, d;
    if (!cJSON_IsString(item) || sscanf(item->valuestring, "%4d-%2d-%2d", &y, &m, &d) != 3 ||
            y < 1900 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) {
        return false;
    }
    if (m < 3) {
        y -= 1;
    }
    *out = (uint8_t)((y + y / 4 - y / 100 + y / 400 + T[m - 1] + d) % 7);
    return true;
}

static const cJSON *array_of(const cJSON *parent, const char *key, int min_size)
{
    const cJSON *array = cJSON_GetObjectItemCaseSensitive(parent, key);
    return cJSON_IsArray(array) && cJSON_GetArraySize(array) >= min_size ? array : NULL;
}

/* --- forecast ----------------------------------------------------------- */

static bool parse_current(const cJSON *root, app_forecast_t *f)
{
    const cJSON *now = cJSON_GetObjectItemCaseSensitive(root, "current");
    const cJSON *is_day = cJSON_GetObjectItemCaseSensitive(now, "is_day");
    if (!get_temp(cJSON_GetObjectItemCaseSensitive(now, "temperature_2m"), &f->now_temp) ||
            !get_clock(cJSON_GetObjectItemCaseSensitive(now, "time"), &f->now_hour,
                       &f->now_minute)) {
        return false;
    }
    f->now_sky = get_sky(cJSON_GetObjectItemCaseSensitive(now, "weather_code"));
    f->now_is_day = !cJSON_IsNumber(is_day) || is_day->valuedouble != 0;
    return true;
}

static bool parse_hourly(const cJSON *root, app_forecast_t *f)
{
    const cJSON *hourly = cJSON_GetObjectItemCaseSensitive(root, "hourly");
    const cJSON *time = array_of(hourly, "time", APP_FORECAST_HOURS);
    const cJSON *temp = array_of(hourly, "temperature_2m", APP_FORECAST_HOURS);
    const cJSON *code = array_of(hourly, "weather_code", APP_FORECAST_HOURS);
    const cJSON *rain = array_of(hourly, "precipitation_probability", APP_FORECAST_HOURS);
    uint8_t minute;
    if (!time || !temp || !code || !rain ||
            !get_clock(cJSON_GetArrayItem(time, 0), &f->first_hour, &minute)) {
        return false;
    }
    const cJSON *t = temp->child, *c = code->child, *r = rain->child;
    for (int i = 0; i < APP_FORECAST_HOURS; ++i, t = t->next, c = c->next, r = r->next) {
        double percent = 0;
        if (!get_temp(t, &f->hour_temp[i]) ||
                (!cJSON_IsNull(r) && !get_number(r, 0, PERCENT_MAX, &percent))) {
            return false;
        }
        f->hour_rain[i] = (uint8_t)lround(percent);     /* null: no estimate, 0 % */
        f->hour_sky[i] = get_sky(c);
    }
    return true;
}

static bool parse_daily(const cJSON *root, app_forecast_t *f)
{
    const cJSON *daily = cJSON_GetObjectItemCaseSensitive(root, "daily");
    const cJSON *time = array_of(daily, "time", APP_FORECAST_DAYS);
    const cJSON *max = array_of(daily, "temperature_2m_max", APP_FORECAST_DAYS);
    const cJSON *min = array_of(daily, "temperature_2m_min", APP_FORECAST_DAYS);
    const cJSON *code = array_of(daily, "weather_code", APP_FORECAST_DAYS);
    if (!time || !max || !min || !code) {
        return false;
    }
    const cJSON *d = time->child, *hi = max->child, *lo = min->child, *c = code->child;
    for (int i = 0; i < APP_FORECAST_DAYS;
            ++i, d = d->next, hi = hi->next, lo = lo->next, c = c->next) {
        if (!get_weekday(d, &f->day_weekday[i]) || !get_temp(hi, &f->day_max[i]) ||
                !get_temp(lo, &f->day_min[i]) || f->day_min[i] > f->day_max[i]) {
            return false;
        }
        f->day_sky[i] = get_sky(c);
    }
    return true;
}

bool app_forecast_parse(const char *json, size_t len, app_forecast_t *out)
{
    if (!json || !out) {
        return false;
    }
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) {
        return false;
    }
    app_forecast_t parsed = *out;       /* keeps the caller's city */
    const bool ok = parse_current(root, &parsed) && parse_hourly(root, &parsed) &&
                    parse_daily(root, &parsed);
    cJSON_Delete(root);
    if (ok) {
        *out = parsed;
    }
    return ok;
}

bool app_forecast_parse_place(const char *json, size_t len, float *out_latitude,
                              float *out_longitude, char *out_city, size_t city_len)
{
    if (!json || !out_latitude || !out_longitude || !out_city || city_len == 0) {
        return false;
    }
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) {
        return false;
    }
    const cJSON *first = cJSON_GetArrayItem(array_of(root, "results", 1), 0);
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(first, "name");
    double lat, lon;
    const bool ok = cJSON_IsString(name) &&
                    get_number(cJSON_GetObjectItemCaseSensitive(first, "latitude"), -90, 90, &lat) &&
                    get_number(cJSON_GetObjectItemCaseSensitive(first, "longitude"), -180, 180, &lon);
    if (ok) {
        *out_latitude = (float)lat;
        *out_longitude = (float)lon;
        app_forecast_clean_city(name->valuestring, out_city, city_len);
    }
    cJSON_Delete(root);
    return ok && out_city[0] != '\0';
}

bool app_forecast_parse_ip_place(const char *json, size_t len, char out_city[APP_FORECAST_PLACE_LEN],
                                 char out_country[3])
{
    if (!json || !out_city || !out_country) {
        return false;
    }
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) {
        return false;
    }
    const cJSON *city = cJSON_GetObjectItemCaseSensitive(root, "city");
    const cJSON *country = cJSON_GetObjectItemCaseSensitive(root, "country_code");
    const bool ok = cJSON_IsString(city) && city->valuestring[0] != '\0' &&
                    strlen(city->valuestring) < APP_FORECAST_PLACE_LEN;
    if (ok) {
        /* Keep the city alone: the lookup may add a district, as in
         * "Springfield (Downtown, Springfield)", which geocoding does not know. */
        const size_t keep = strcspn(city->valuestring, "(,");
        snprintf(out_city, APP_FORECAST_PLACE_LEN, "%.*s", (int)keep, city->valuestring);
        for (size_t n = strlen(out_city); n > 0 && out_city[n - 1] == ' '; --n) {
            out_city[n - 1] = '\0';
        }
        const char *code = cJSON_IsString(country) ? country->valuestring : "";
        const bool letters = strlen(code) == 2 && code[0] >= 'A' && code[0] <= 'Z' &&
                             code[1] >= 'A' && code[1] <= 'Z';
        snprintf(out_country, 3, "%s", letters ? code : "");
    }
    cJSON_Delete(root);
    return ok && out_city[0] != '\0';
}

/* --- city names --------------------------------------------------------- */

/* ASCII stand-ins for U+00C0..U+00FF and U+0100..U+017F; DROPPED = leave out. */
static const char LATIN1[] =
    "AAAAAAACEEEEIIIIDNOOOOO?OUUUUYTsaaaaaaaceeeeiiiidnooooo?ouuuuyty";
static const char LATIN_EXT_A[] =
    "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGg"
    "GgGgHhHhIiIiIiIiIiJjJjKkkLlLlLlL"
    "lLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSs"
    "SsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";

static bool font_has(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == ' ' || c == '-' || c == '.' || c == '\'';
}

void app_forecast_clean_city(const char *utf8, char *out, size_t out_len)
{
    if (!out || out_len == 0) {
        return;
    }
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)(utf8 ? utf8 : "");
    while (*p && n + 1 < out_len) {
        unsigned cp;
        if (*p < 0x80) {
            cp = *p++;
        } else if ((*p & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
            cp = ((p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu);
            p += 2;
        } else {
            ++p;                        /* longer sequences: skip lead and tails */
            while ((*p & 0xC0) == 0x80) {
                ++p;
            }
            continue;
        }
        char c = DROPPED;
        if (cp < 0x80) {
            c = (char)cp;
        } else if (cp >= 0xC0 && cp <= 0xFF) {
            c = LATIN1[cp - 0xC0];
        } else if (cp >= 0x100 && cp <= 0x17F) {
            c = LATIN_EXT_A[cp - 0x100];
        }
        if (c != DROPPED && font_has(c) && !(c == ' ' && (n == 0 || out[n - 1] == ' '))) {
            out[n++] = c;
        }
    }
    while (n > 0 && out[n - 1] == ' ') {
        --n;
    }
    out[n] = '\0';
}
