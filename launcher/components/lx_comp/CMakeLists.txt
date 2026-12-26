idf_component_register(
    SRCS "lx_comp.c" "lx_comp_overlay.c"
    INCLUDE_DIRS "include"
    REQUIRES bsp
    PRIV_REQUIRES esp_driver_ppa esp_mm esp_timer heap lx_common lx_gfx lx_input
)
