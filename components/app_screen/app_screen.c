// SPDX-License-Identifier: Apache-2.0
/* Brightness and screen sleep from the board's Vibe Mode settings.
 * Single instance. The screen task owns dimming and waking and is the only
 * caller of apply. The touch filter runs on the GSP UI task and owns the wake
 * filter; the two share the dimmed flag and the last-touch tick (atomics). */

#include "app_screen.h"

#include <stdatomic.h>

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "screen_policy.h"

typedef bool (*app_screen_get_xy_fn)(esp_lcd_touch_handle_t tp, uint16_t *x, uint16_t *y,
                                     uint16_t *strength, uint8_t *point_num,
                                     uint8_t max_point_num);

/* Vibe Mode's preference store (docs/vibe-settings.md); read-only here. The
 * partition is MOSAICO_SYSMETA_PARTITION, which utils keeps private. */
#define VIBE_PARTITION "sysmeta"
#define VIBE_NAMESPACE "vibe_prefs"
#define VIBE_KEY_BRIGHTNESS "brightness"
#define VIBE_KEY_TIMEOUT "timeout"

/* The app's own Dim screen setting, next to Auto-rotate's. */
#define APP_NAMESPACE "weather_dots"
#define APP_KEY_DIM "dim_screen"
#define DIM_DEFAULT 1

#define TASK_STACK_BYTES 3072
#define TASK_PRIORITY 2                 /* below the GSP render task (4) */
#define RETRY_MS 1000                   /* after a failed brightness change */

static const char *TAG = "app_screen";

static struct {
    atomic_bool dim_enabled;            /* Dim screen; written by dim_set */
    atomic_bool dim_loaded;
    bool started;
    app_screen_config_t config;
    TaskHandle_t task;
    atomic_bool dimmed;
    atomic_bool wake_requested;
    atomic_uint last_touch;             /* TickType_t of the latest press */
    screen_touch_filter_t filter;       /* GSP UI task only */
    app_screen_get_xy_fn driver_get_xy; /* the touch driver's own reader */
} s_screen = {
    .dim_enabled = DIM_DEFAULT,
};

static bool read_u32(nvs_handle_t nvs, const char *key, uint32_t *out)
{
    const esp_err_t err = nvs_get_u32(nvs, key, out);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Vibe setting %s unreadable (%s); using the default",
                 key, esp_err_to_name(err));
    }
    return err == ESP_OK;
}

void app_screen_prefs_load(app_screen_prefs_t *out)
{
    uint32_t brightness = 0;
    uint32_t timeout = 0;
    bool has_brightness = false;
    bool has_timeout = false;
    nvs_handle_t nvs;
    esp_err_t err = nvs_flash_init_partition(VIBE_PARTITION);
    if (err == ESP_OK) {
        err = nvs_open_from_partition(VIBE_PARTITION, VIBE_NAMESPACE,
                                      NVS_READONLY, &nvs);
    }
    if (err == ESP_OK) {
        has_brightness = read_u32(nvs, VIBE_KEY_BRIGHTNESS, &brightness);
        has_timeout = read_u32(nvs, VIBE_KEY_TIMEOUT, &timeout);
        nvs_close(nvs);
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Vibe settings unavailable (%s); using defaults", esp_err_to_name(err));
    }
    out->brightness = screen_brightness_from_pref(has_brightness, brightness);
    out->timeout_s = screen_timeout_from_pref(has_timeout, timeout);
    ESP_LOGI(TAG, "Board brightness %u%%, screen timeout %lu s%s",
             (unsigned)out->brightness, (unsigned long)out->timeout_s,
             out->timeout_s == 0 ? " (never)" : "");
}

/* Wraps the touch driver's get_xy, which esp_lcd_touch calls on the GSP UI
 * task for every poll, released or not. Hiding a touch here reads as "no
 * touch" upstream; esp_lcd_touch's process_coordinates hook is unsuitable: it
 * never sees a release, and a zeroed count fails the driver's track-ID read. */
static bool filter_get_xy(esp_lcd_touch_handle_t tp, uint16_t *x, uint16_t *y,
                          uint16_t *strength, uint8_t *point_num, uint8_t max_point_num)
{
    const bool touched = s_screen.driver_get_xy(tp, x, y, strength, point_num, max_point_num);
    const bool pressed = touched && *point_num > 0;
    if (pressed) {
        atomic_store(&s_screen.last_touch, (unsigned)xTaskGetTickCount());
    }
    bool wake = false;
    const bool hide = screen_touch_filter_step(&s_screen.filter, pressed,
                                               atomic_load(&s_screen.dimmed), &wake);
    if (wake && !atomic_exchange(&s_screen.wake_requested, true) && s_screen.task) {
        xTaskNotifyGive(s_screen.task);
    }
    if (hide) {
        *point_num = 0;
        return false;
    }
    return touched;
}

void app_screen_attach_touch(esp_lcd_touch_handle_t touch)
{
    if (touch && touch->get_xy && touch->get_xy != filter_get_xy) {
        s_screen.driver_get_xy = touch->get_xy;
        touch->get_xy = filter_get_xy;
    }
}

static void load_dim(void)
{
    nvs_handle_t nvs;
    uint8_t value = DIM_DEFAULT;
    if (nvs_open(APP_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK) {
        if (nvs_get_u8(nvs, APP_KEY_DIM, &value) != ESP_OK) {
            value = DIM_DEFAULT;        /* never saved: default */
        }
        nvs_close(nvs);
    }
    atomic_store(&s_screen.dim_enabled, value != 0);
    atomic_store(&s_screen.dim_loaded, true);
}

bool app_screen_dim_get(void)
{
    if (!atomic_load(&s_screen.dim_loaded)) {
        load_dim();
    }
    return atomic_load(&s_screen.dim_enabled);
}

esp_err_t app_screen_dim_set(bool enabled)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(APP_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(nvs, APP_KEY_DIM, enabled ? 1 : 0);
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    if (err != ESP_OK) {
        return err;
    }
    atomic_store(&s_screen.dim_loaded, true);
    atomic_store(&s_screen.dim_enabled, enabled);
    /* The tap that changed it restarts the idle time. */
    atomic_store(&s_screen.last_touch, (unsigned)xTaskGetTickCount());
    ESP_LOGI(TAG, "Dim screen %s", enabled ? "on" : "off");
    if (s_screen.task) {
        xTaskNotifyGive(s_screen.task);
    }
    return ESP_OK;
}

static bool apply(uint8_t percent)
{
    const esp_err_t err = s_screen.config.apply(s_screen.config.ctx, percent);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Brightness %u%% not applied (%s)", (unsigned)percent,
                 esp_err_to_name(err));
    }
    return err == ESP_OK;
}

/* Returns how long to wait before the next check. */
static TickType_t step(TickType_t timeout)
{
    const uint8_t full = s_screen.config.prefs.brightness;
    const bool dim_enabled = atomic_load(&s_screen.dim_enabled);
    if (atomic_load(&s_screen.dimmed)) {
        if (dim_enabled && !atomic_load(&s_screen.wake_requested)) {
            return portMAX_DELAY;
        }
        if (!apply(full)) {
            return pdMS_TO_TICKS(RETRY_MS);     /* stays dimmed; touches stay hidden */
        }
        atomic_store(&s_screen.last_touch, (unsigned)xTaskGetTickCount());
        atomic_store(&s_screen.dimmed, false);
        atomic_store(&s_screen.wake_requested, false);
        ESP_LOGI(TAG, "Screen woke to %u%%", (unsigned)full);
        return timeout;
    }
    if (!dim_enabled) {
        return portMAX_DELAY;                   /* Dim screen on notifies the task */
    }
    const TickType_t idle = xTaskGetTickCount() - (TickType_t)atomic_load(&s_screen.last_touch);
    if (idle < timeout) {
        return timeout - idle;
    }
    /* Hide touches from now on, so a tap during the change wakes rather than presses. */
    atomic_store(&s_screen.wake_requested, false);
    atomic_store(&s_screen.dimmed, true);
    const uint8_t dim = screen_dim_level(full);
    if (!apply(dim)) {
        atomic_store(&s_screen.dimmed, false);
        atomic_store(&s_screen.last_touch, (unsigned)xTaskGetTickCount());
        return timeout;                         /* try again after another idle period */
    }
    ESP_LOGI(TAG, "Screen dimmed to %u%%", (unsigned)dim);
    return portMAX_DELAY;                       /* a wake request notifies the task */
}

static void screen_task(void *arg)
{
    (void)arg;
    const TickType_t timeout = pdMS_TO_TICKS(s_screen.config.prefs.timeout_s * 1000U);
    TickType_t wait = timeout;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, wait);
        wait = step(timeout);
    }
}

esp_err_t app_screen_start(const app_screen_config_t *config)
{
    ESP_RETURN_ON_FALSE(config && config->apply, ESP_ERR_INVALID_ARG, TAG, "apply is required");
    ESP_RETURN_ON_FALSE(!s_screen.started, ESP_ERR_INVALID_STATE, TAG, "already started");
    s_screen.config = *config;
    s_screen.started = true;
    ESP_LOGI(TAG, "Dim screen %s", app_screen_dim_get() ? "on" : "off");
    if (config->prefs.timeout_s == 0) {
        return ESP_OK;                          /* never dims: no task */
    }
    atomic_store(&s_screen.last_touch, (unsigned)xTaskGetTickCount());
    if (xTaskCreate(screen_task, "app_screen", TASK_STACK_BYTES, NULL, TASK_PRIORITY,
                    &s_screen.task) != pdPASS) {
        s_screen.task = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
