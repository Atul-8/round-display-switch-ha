idf_component_register(
    SRCS "src/gesture.c" "src/onoff.c" "src/cfg_service.c"
    INCLUDE_DIRS "include"
    REQUIRES rd_shared
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)