idf_component_register(
    SRC_DIRS "."
    INCLUDE_DIRS "."
    REQUIRES espressif__esp_board_manager
)
idf_component_set_property(${COMPONENT_NAME} WHOLE_ARCHIVE TRUE)
