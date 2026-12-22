// SPDX-License-Identifier: Apache-2.0
/* Small HTTPS GETs for the location lookup, geocoding and the forecast. */

#include <stdio.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wnet_priv.h"

#define HTTP_TIMEOUT_MS 10000
#define HTTP_ATTEMPTS 3                 /* backoff 1, 2 s between them */
#define HTTP_STATUS_OK 200
#define HTTP_STATUS_SERVER_ERROR 500

static esp_err_t get_once(const char *url, char *body, size_t cap, size_t *out_len)
{
    const esp_http_client_config_t config = {
        .url = url,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .disable_auto_redirect = true,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        return ESP_ERR_NO_MEM;
    }
    size_t total = 0;
    esp_err_t err = esp_http_client_open(client, 0);
    if (err == ESP_OK) {
        const int64_t length = esp_http_client_fetch_headers(client);
        const int status = esp_http_client_get_status_code(client);
        if (length < 0 || status >= HTTP_STATUS_SERVER_ERROR) {
            err = ESP_ERR_TIMEOUT;      /* worth another try */
        } else if (status != HTTP_STATUS_OK) {
            err = ESP_FAIL;
        } else {
            int got = 0;
            while (total < cap - 1 &&
                    (got = esp_http_client_read(client, body + total, (int)(cap - 1 - total))) > 0) {
                total += (size_t)got;
            }
            if (got < 0) {
                err = ESP_ERR_TIMEOUT;
            } else if (!esp_http_client_is_complete_data_received(client)) {
                err = total >= cap - 1 ? ESP_ERR_INVALID_SIZE : ESP_ERR_TIMEOUT;
            }
        }
    }
    esp_http_client_cleanup(client);
    body[total] = '\0';
    *out_len = total;
    return err;
}

esp_err_t wnet_http_get(const char *url, char *body, size_t cap, size_t *out_len)
{
    if (!url || !body || cap < 2 || !out_len) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < HTTP_ATTEMPTS; ++attempt) {
        if (attempt > 0) {
            vTaskDelay(pdMS_TO_TICKS(1000 << (attempt - 1)));
        }
        err = get_once(url, body, cap, out_len);
        if (err != ESP_ERR_TIMEOUT && err != ESP_ERR_HTTP_CONNECT && err != ESP_ERR_NO_MEM) {
            break;                      /* success, or a failure that repeats */
        }
    }
    return err;
}

bool wnet_url_append_encoded(char *out, size_t cap, const char *s)
{
    static const char HEX[] = "0123456789ABCDEF";
    size_t n = strnlen(out, cap);
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        const bool plain = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
                           (*p >= '0' && *p <= '9') || *p == '-' || *p == '.' ||
                           *p == '_' || *p == '~';
        if (n + (plain ? 1 : 3) >= cap) {
            return false;
        }
        if (plain) {
            out[n++] = (char)*p;
        } else {
            out[n++] = '%';
            out[n++] = HEX[*p >> 4];
            out[n++] = HEX[*p & 0xF];
        }
    }
    out[n] = '\0';
    return true;
}
