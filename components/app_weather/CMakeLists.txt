idf_component_register(SRCS "app_weather.c" "app_weather_pages.c" "app_weather_city.c"
                            "app_weather_settings.c"
    INCLUDE_DIRS "include"
    REQUIRES esp-gsp app_forecast
    PRIV_REQUIRES app_cities)
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/gsp_bundle.cmake")
mosaico_gsp_add_ui_bundle(${COMPONENT_LIB} "ui/main.json")
