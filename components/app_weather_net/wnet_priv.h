// SPDX-License-Identifier: Apache-2.0
/* Private to app_weather_net: shared by wnet_service.c (state, update task,
 * storage), wnet_wifi.c (station and reconnects) and wnet_http.c (HTTPS GETs). */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "app_config.h"
#include "esp_err.h"

/* Wi-Fi (wnet_wifi.c): joins the network and reports link changes. */
esp_err_t wnet_wifi_start(const app_config_wifi_t *wifi);

/* Service hooks the Wi-Fi events call (wnet_service.c); any task. */
void wnet_service_online(void);
void wnet_service_offline(void);

/* GET url into body (NUL-terminated, at most cap - 1 bytes). Retries timeouts
 * and server errors a few times with backoff. ESP_OK only for HTTP 200 with
 * a complete body that fits; ESP_ERR_INVALID_SIZE when it does not fit. */
esp_err_t wnet_http_get(const char *url, char *body, size_t cap, size_t *out_len);

/* Append s percent-encoded (RFC 3986 unreserved kept) to out; false if it
 * does not fit. */
bool wnet_url_append_encoded(char *out, size_t cap, const char *s);
