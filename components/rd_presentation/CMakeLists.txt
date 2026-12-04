idf_component_register(
    SRCS "src/ui.c"
    INCLUDE_DIRS "include"
    REQUIRES rd_interface rd_core rd_shared esp_timer
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)