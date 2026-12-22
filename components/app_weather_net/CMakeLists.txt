idf_component_register(SRCS "wnet_service.c" "wnet_wifi.c" "wnet_http.c"
    INCLUDE_DIRS "include"
    REQUIRES app_config app_forecast
    PRIV_REQUIRES app_cities esp_http_client esp-tls esp_wifi esp_netif esp_event esp_timer
                  freertos log mbedtls nvs_flash)
