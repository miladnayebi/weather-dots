// SPDX-License-Identifier: Apache-2.0
/* Station mode on the Vibe Mode network; retries forever after a drop. */

#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mbedtls/platform_util.h"
#include "wnet_priv.h"

#define RECONNECT_DELAY_US (5 * 1000 * 1000)

static const char *TAG = "wnet_wifi";

/* Created once by wnet_wifi_start() on the startup task; used by the event task. */
static esp_timer_handle_t s_reconnect;

static void reconnect(void *arg)
{
    (void)arg;
    const esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Reconnect failed to start (%s)", esp_err_to_name(err));
    }
}

static void on_wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        reconnect(NULL);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wnet_service_offline();
        ESP_LOGI(TAG, "Wi-Fi disconnected; retrying in %d s", RECONNECT_DELAY_US / 1000000);
        if (!esp_timer_is_active(s_reconnect)) {
            esp_timer_start_once(s_reconnect, RECONNECT_DELAY_US);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ESP_LOGI(TAG, "Wi-Fi connected");
        wnet_service_online();
    }
}

static esp_err_t ignore_invalid_state(esp_err_t err)
{
    /* Another component may already own the default netif stack/event loop. */
    return err == ESP_ERR_INVALID_STATE ? ESP_OK : err;
}

esp_err_t wnet_wifi_start(const app_config_wifi_t *wifi)
{
    esp_err_t err = ignore_invalid_state(esp_netif_init());
    if (err == ESP_OK) {
        err = ignore_invalid_state(esp_event_loop_create_default());
    }
    if (err != ESP_OK) {
        return err;
    }
    if (!esp_netif_create_default_wifi_sta()) {
        return ESP_FAIL;
    }
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&init);
    if (err != ESP_OK) {
        return err;
    }
    const esp_timer_create_args_t timer_args = { .callback = reconnect, .name = "wifi_retry" };
    err = esp_timer_create(&timer_args, &s_reconnect);
    if (err == ESP_OK) {
        err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, NULL);
    }
    if (err == ESP_OK) {
        err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi_event, NULL);
    }
    if (err != ESP_OK) {
        return err;
    }

    wifi_config_t config = { 0 };
    /* Lengths were validated by app_config; copies stay NUL-terminated. */
    memcpy(config.sta.ssid, wifi->ssid, strnlen(wifi->ssid, sizeof(config.sta.ssid)));
    memcpy(config.sta.password, wifi->password,
           strnlen(wifi->password, sizeof(config.sta.password)));
    config.sta.threshold.authmode = wifi->password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    config.sta.pmf_cfg.capable = true;

    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err == ESP_OK) {
        err = esp_wifi_set_mode(WIFI_MODE_STA);
    }
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_STA, &config);
    }
    mbedtls_platform_zeroize(&config, sizeof(config));
    if (err != ESP_OK) {
        return err;
    }
    return esp_wifi_start();
}
