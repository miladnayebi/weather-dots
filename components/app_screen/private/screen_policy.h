// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Pure screen policy: Vibe preference checks, the dim level and the wake-tap
 * filter. No ESP-IDF dependencies, so it can be tested on the host. */

#include <stdbool.h>
#include <stdint.h>

/* Vibe Mode limits for vibe_prefs/brightness (panel percent). */
#define SCREEN_BRIGHTNESS_MIN 20U
#define SCREEN_BRIGHTNESS_MAX 100U
#define SCREEN_BRIGHTNESS_DEFAULT 80U
/* Vibe Mode limit for vibe_prefs/timeout (seconds; 0 never sleeps). */
#define SCREEN_TIMEOUT_MAX_S 600U
#define SCREEN_TIMEOUT_DEFAULT_S 0U
/* Dimmed clock: a quarter of the user's level (Vibe's 20% AOD at the default
 * 80%), never below this floor so the time stays readable. */
#define SCREEN_DIM_DIVISOR 4U
#define SCREEN_DIM_MIN 5U

/* raw is ignored unless present; out-of-range values fall back to the default. */
uint8_t screen_brightness_from_pref(bool present, uint32_t raw);
uint32_t screen_timeout_from_pref(bool present, uint32_t raw);
uint8_t screen_dim_level(uint8_t brightness);

/* Hides the touch that wakes a dimmed screen until the finger lifts, so the
 * wake tap never presses anything. */
typedef struct {
    bool swallowing;
} screen_touch_filter_t;

/* One touch reading. Returns true when the reading must be hidden from the UI;
 * sets *wake when a press arrived while dimmed. */
bool screen_touch_filter_step(screen_touch_filter_t *filter, bool pressed, bool dimmed,
                              bool *wake);
