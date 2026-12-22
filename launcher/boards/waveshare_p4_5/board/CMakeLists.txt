idf_component_register(
    SRCS "board.c" "board_display.c" "board_touch.c" "board_audio.c" "esp_lcd_hx8394.c"
    INCLUDE_DIRS "."
    REQUIRES bsp fatfs vfs sdmmc spi_flash esp_psram esp_timer esp_driver_sdmmc
             esp_driver_gpio esp_driver_ledc esp_lcd esp_hw_support esp_mm
             esp_driver_i2c esp_driver_i2s
    WHOLE_ARCHIVE
)
