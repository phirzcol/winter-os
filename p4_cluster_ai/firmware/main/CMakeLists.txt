set(ND_SCHEMA_PATH "${CMAKE_CURRENT_LIST_DIR}/../tools_p4box.json")

file(READ "${ND_SCHEMA_PATH}" ND_SCHEMA_RAW)
string(REGEX REPLACE "[\r\n]" "" ND_SCHEMA_RAW "${ND_SCHEMA_RAW}")
string(STRIP "${ND_SCHEMA_RAW}" ND_SCHEMA_RAW)
string(REPLACE "\\" "\\\\" ND_SCHEMA_ESC "${ND_SCHEMA_RAW}")
string(REPLACE "\"" "\\\"" ND_SCHEMA_ESC "${ND_SCHEMA_ESC}")
configure_file("${CMAKE_CURRENT_LIST_DIR}/tools_schema.h.in"
               "${CMAKE_CURRENT_BINARY_DIR}/generated/tools_schema.h" @ONLY)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ND_SCHEMA_PATH}")

idf_component_register(
    SRCS "main.c" "p4_spi_bus.c"
    INCLUDE_DIRS "${CMAKE_CURRENT_BINARY_DIR}/generated"
    REQUIRES needle esp_driver_gpio esp_driver_uart esp_driver_spi esp_partition esp_timer esp_psram esp_mm
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O3 -DND_PROFILE)
