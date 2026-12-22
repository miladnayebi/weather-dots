// SPDX-License-Identifier: Apache-2.0
#pragma once
/* The forecast the app shows, and the parser for Open-Meteo's reply.
 * Portable C over cJSON: no ESP-IDF, FreeRTOS or network code, so the device
 * and the simulator share it. A forecast is a plain value; copy it freely. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APP_FORECAST_HOURS 12           /**< hourly entries, starting at the current hour */
#define APP_FORECAST_DAYS 4             /**< daily entries, starting today */
#define APP_FORECAST_CITY_LEN 16        /**< display city, terminator included */

/** Query part shared by every forecast request (coordinates come first). */
#define APP_FORECAST_QUERY \
    "&current=temperature_2m,weather_code,is_day" \
    "&hourly=temperature_2m,weather_code,precipitation_probability" \
    "&daily=temperature_2m_max,temperature_2m_min,weather_code" \
    "&forecast_hours=12&forecast_days=4&timezone=auto"

/** Weather groups the app draws; Open-Meteo's WMO codes map onto these. */
typedef enum {
    APP_SKY_CLEAR = 0,
    APP_SKY_MOSTLY_CLEAR,
    APP_SKY_PARTLY_CLOUDY,
    APP_SKY_OVERCAST,
    APP_SKY_FOG,
    APP_SKY_DRIZZLE,
    APP_SKY_RAIN,
    APP_SKY_FREEZING_RAIN,
    APP_SKY_SHOWERS,
    APP_SKY_SNOW,
    APP_SKY_THUNDER,
    APP_SKY_COUNT
} app_sky_t;

/** One complete forecast. Temperatures are tenths of a degree Celsius;
 * times are local to the forecast's place (Open-Meteo timezone=auto). */
typedef struct {
    char city[APP_FORECAST_CITY_LEN];   /**< filled by the caller, not the parser */
    int16_t now_temp;
    app_sky_t now_sky;
    bool now_is_day;
    uint8_t now_hour;                   /**< 0..23, time of the current reading */
    uint8_t now_minute;                 /**< 0..59 */
    int16_t hour_temp[APP_FORECAST_HOURS];
    uint8_t hour_rain[APP_FORECAST_HOURS];  /**< precipitation probability, 0..100 % */
    app_sky_t hour_sky[APP_FORECAST_HOURS];
    uint8_t first_hour;                 /**< 0..23, local hour of hour_*[0] */
    int16_t day_min[APP_FORECAST_DAYS];
    int16_t day_max[APP_FORECAST_DAYS];
    app_sky_t day_sky[APP_FORECAST_DAYS];
    uint8_t day_weekday[APP_FORECAST_DAYS];  /**< 0 = Sunday .. 6 = Saturday */
} app_forecast_t;

/** Parse Open-Meteo's forecast reply (APP_FORECAST_QUERY) into *out, leaving
 * out->city untouched. Every value is range-checked; the reply must hold at
 * least APP_FORECAST_HOURS hours and APP_FORECAST_DAYS days. Returns false and
 * leaves *out unchanged on any missing or invalid value or allocation failure. */
bool app_forecast_parse(const char *json, size_t len, app_forecast_t *out);

/** Parse Open-Meteo's geocoding reply: the first result's coordinates and
 * name (cleaned with app_forecast_clean_city). Returns false when there is no
 * valid result. */
bool app_forecast_parse_place(const char *json, size_t len, float *out_latitude,
                              float *out_longitude, char *out_city, size_t city_len);

/** Buffer size for a raw place name from the IP lookup, terminator included. */
#define APP_FORECAST_PLACE_LEN 64

/** Parse the IP lookup reply ({"city": ..., "country_code": ...}): the raw
 * UTF-8 city up to any "(" or "," (for geocoding) and the two-letter country
 * code ("" when absent).
 * Returns false without a usable city. */
bool app_forecast_parse_ip_place(const char *json, size_t len, char out_city[APP_FORECAST_PLACE_LEN],
                                 char out_country[3]);

/** Map a WMO weather code to the app's group; unknown codes are OVERCAST. */
app_sky_t app_forecast_sky(int wmo_code);

/** True for groups with falling rain, drizzle, snow or thunder. */
bool app_forecast_sky_is_wet(app_sky_t sky);

/** Short English name, e.g. "Partly cloudy". */
const char *app_forecast_sky_name(app_sky_t sky);

/** Copy a UTF-8 place name into out as the font's ASCII: common Latin letters
 * with accents lose them, other characters are dropped, and the result is cut
 * to fit. out_len must be at least 1. */
void app_forecast_clean_city(const char *utf8, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif
