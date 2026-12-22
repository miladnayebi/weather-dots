// SPDX-License-Identifier: Apache-2.0
#include "app_cities.h"

#include <string.h>

#include "app_cities_data.h"

size_t app_cities_count(void)
{
    return APP_CITIES_COUNT;
}

const app_cities_city_t *app_cities_get(size_t i)
{
    return i < APP_CITIES_COUNT ? &APP_CITIES[i] : NULL;
}

int app_cities_find(const char *name)
{
    if (!name) {
        return -1;
    }
    for (unsigned i = 0; i < APP_CITIES_COUNT; ++i) {
        if (strcmp(APP_CITIES[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}
