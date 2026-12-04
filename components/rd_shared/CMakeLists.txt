idf_component_register(
    SRCS "src/qoi.c" "src/canvas.c" "src/config_defaults.c" "src/anim.c" "src/rd_kv.c"
    INCLUDE_DIRS "include"
)

# ?C：同时被 host 单测直接编译（testing/host/Makefile?set(COMPONENT_ADD_INCLUDEDIRS "include")
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)