idf_component_register(
    SRCS "board.c" "board_display.c" "board_devices.c"
    INCLUDE_DIRS "."
    REQUIRES bsp
    PRIV_REQUIRES gen_bmgr_codes s31_board_support espressif__esp_board_manager
                  espressif__esp_codec_dev espressif__esp_lcd_touch esp_lcd
                  esp_driver_gpio esp_driver_ledc esp_timer
    WHOLE_ARCHIVE
)
