idf_component_register(
    SRCS
        "src/nd_cact.c"
        "src/nd_grammar.c"
        "src/nd_model.c"
        "src/nd_pie_p4.S"
        "src/nd_quant.c"
        "src/nd_sample.c"
        "src/nd_tokenizer.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_timer
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O3 -ffast-math -funroll-loops -DND_PROFILE)
