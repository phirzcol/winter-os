idf_component_register(
    SRCS "board.c"
    INCLUDE_DIRS "."
    REQUIRES bsp spi_flash esp_psram esp_timer esp_driver_gpio esp_hw_support
    WHOLE_ARCHIVE
)
