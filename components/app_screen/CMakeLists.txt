idf_component_register(SRCS "app_screen.c" "screen_policy.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "private"
    REQUIRES esp_lcd_touch
    PRIV_REQUIRES freertos log nvs_flash)
