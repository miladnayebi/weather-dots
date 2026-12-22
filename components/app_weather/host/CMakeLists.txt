cmake_minimum_required(VERSION 3.20)
project(weather_backend LANGUAGES C)

if(NOT ESP_GSP_COMPONENT_DIR AND DEFINED ENV{ESP_GSP_COMPONENT_DIR})
    set(ESP_GSP_COMPONENT_DIR "$ENV{ESP_GSP_COMPONENT_DIR}")
endif()
set(MANAGED "${CMAKE_CURRENT_LIST_DIR}/../../../managed_components")
if(NOT ESP_GSP_COMPONENT_DIR)
    get_filename_component(candidate "${MANAGED}/espressif__esp-gsp" ABSOLUTE)
    if(EXISTS "${candidate}/tools/sim_bridge/CMakeLists.txt")
        set(ESP_GSP_COMPONENT_DIR "${candidate}")
    endif()
endif()
if(NOT EXISTS "${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge/CMakeLists.txt")
    message(FATAL_ERROR
        "Install espressif/esp-gsp first (idf.py reconfigure), or set ESP_GSP_COMPONENT_DIR")
endif()
# The forecast parser uses the same cJSON the firmware resolves.
get_filename_component(CJSON_DIR "${MANAGED}/espressif__cjson/cJSON" ABSOLUTE)
if(NOT EXISTS "${CJSON_DIR}/cJSON.c")
    message(FATAL_ERROR "Resolve espressif/cjson first (idf.py reconfigure)")
endif()

add_subdirectory("${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge" sim_bridge)
gsp_add_backend(weather_backend
    SOURCES ../app_weather.c ../app_weather_pages.c ../app_weather_city.c
            ../app_weather_settings.c platform_pc.c
            ../../app_forecast/app_forecast.c
            ../../app_cities/app_cities.c ../../app_cities/cities_data.c
            "${CJSON_DIR}/cJSON.c"
    INCLUDE_DIRECTORIES ../include .. ../../app_forecast/include ../../app_cities/include
                        ../../app_cities "${CJSON_DIR}"
    SCENES ../ui/main.json)
foreach(target weather_backend weather_backend_module weather_backend_backend)
    if(TARGET ${target})
        target_compile_definitions(${target} PRIVATE
            WEATHER_FIXTURE_DIR="${CMAKE_CURRENT_LIST_DIR}/fixtures")
        target_link_libraries(${target} PRIVATE m)     # lround in the parser and pages
    endif()
endforeach()
