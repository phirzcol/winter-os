idf_component_register(
    SRCS
        "lx_cluster.c"
        "lx_cluster_kernels.c"
        "coremark/core_main.c"
        "coremark/core_list_join.c"
        "coremark/core_matrix.c"
        "coremark/core_state.c"
        "coremark/core_util.c"
        "coremark/core_portme.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "coremark"
    REQUIRES bsp lx_net
    PRIV_REQUIRES lwip esp_netif esp_event esp_timer heap nvs_flash esp_hw_support esp_system espressif__eppp_link
)

set_source_files_properties(
    coremark/core_main.c
    coremark/core_list_join.c
    coremark/core_matrix.c
    coremark/core_state.c
    coremark/core_util.c
    coremark/core_portme.c
    PROPERTIES COMPILE_OPTIONS
        "-O3;-funroll-all-loops;-finline-limit=600;-fno-common;-Wno-unused-variable;-Wno-unused-but-set-variable"
)

set_source_files_properties(
    lx_cluster_kernels.c
    PROPERTIES COMPILE_OPTIONS "-O2"
)
