// SPDX-License-Identifier: Apache-2.0
#include "screen_policy.h"

#include <stddef.h>

uint8_t screen_brightness_from_pref(bool present, uint32_t raw)
{
    if (!present || raw < SCREEN_BRIGHTNESS_MIN || raw > SCREEN_BRIGHTNESS_MAX) {
        return (uint8_t)SCREEN_BRIGHTNESS_DEFAULT;
    }
    return (uint8_t)raw;
}

uint32_t screen_timeout_from_pref(bool present, uint32_t raw)
{
    if (!present || raw > SCREEN_TIMEOUT_MAX_S) {
        return SCREEN_TIMEOUT_DEFAULT_S;
    }
    return raw;
}

uint8_t screen_dim_level(uint8_t brightness)
{
    const unsigned dim = brightness / SCREEN_DIM_DIVISOR;
    if (dim < SCREEN_DIM_MIN) {
        return brightness < SCREEN_DIM_MIN ? brightness : (uint8_t)SCREEN_DIM_MIN;
    }
    return (uint8_t)dim;
}

bool screen_touch_filter_step(screen_touch_filter_t *filter, bool pressed, bool dimmed,
                              bool *wake)
{
    *wake = false;
    if (!pressed) {
        filter->swallowing = false;     /* finger lifted: the next touch is normal */
        return false;
    }
    if (dimmed) {
        filter->swallowing = true;
        *wake = true;
    }
    return filter->swallowing;
}
