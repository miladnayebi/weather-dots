// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Screen brightness and sleep that follow the board's Vibe Mode settings:
 * the user's brightness, and a dimmed clock after the screen timeout that a
 * tap wakes. Single instance; see ../README.md. */

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_lcd_touch.h"

#ifdef __cplusplus
extern "C" {
#endif

/** The board's display preferences from Vibe Mode. */
typedef struct {
    uint8_t brightness;     /**< panel percent, 20..100 */
    uint32_t timeout_s;     /**< idle seconds before dimming; 0 never dims */
} app_screen_prefs_t;

/** Set the panel brightness in percent; returns ESP_OK when shown. */
typedef esp_err_t (*app_screen_apply_fn)(void *ctx, uint8_t percent);

typedef struct {
    app_screen_prefs_t prefs;
    app_screen_apply_fn apply;      /**< required; called only on the screen task */
    void *ctx;
} app_screen_config_t;

/** Read vibe_prefs/brightness and vibe_prefs/timeout (read-only, sysmeta
 * partition). Missing or invalid values use Vibe's fallbacks (80%, never);
 * never fails. Task context; never writes Vibe Mode's settings. */
void app_screen_prefs_load(app_screen_prefs_t *out);

/** Route touch readings through the wake filter. Call once before GSP starts,
 * with the touch handle GSP will read; NULL (no touch) is accepted. */
void app_screen_attach_touch(esp_lcd_touch_handle_t touch);

/** Start the idle timer task. The screen must already show prefs.brightness.
 * ESP_ERR_INVALID_ARG without apply, ESP_ERR_INVALID_STATE on a second start,
 * ESP_ERR_NO_MEM when the task cannot be created (the screen then never dims).
 * With timeout 0 no task is created and the screen stays at full brightness.
 * Loads the Dim screen setting if app_screen_dim_get() has not yet. */
esp_err_t app_screen_start(const app_screen_config_t *config);

/** The clock's own Dim screen setting (default on): on dims after the board's
 * screen timeout, off keeps full brightness. Any task, after nvs_flash_init();
 * the first call loads it from NVS. */
bool app_screen_dim_get(void);

/** Change Dim screen, save it in the app's NVS and wake the screen task: off
 * also brings back full brightness. Any task; short NVS write. On a save error
 * the setting is unchanged. */
esp_err_t app_screen_dim_set(bool enabled);

#ifdef __cplusplus
}
#endif
