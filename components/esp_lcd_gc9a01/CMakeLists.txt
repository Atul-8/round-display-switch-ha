idf_component_register(SRCS "esp_lcd_gc9a01.c"
                       INCLUDE_DIRS "include"
                       REQUIRES "esp_lcd"
                       PRIV_REQUIRES "driver")

# 原本由 espressif/cmake_utilities 的 cu_pkg_define_version() 注入；
# 本项目 vendor 该组件且 VM 无外网，故在此显式定义版本宏（对应组件 2.0.4）。
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    ESP_LCD_GC9A01_VER_MAJOR=2
    ESP_LCD_GC9A01_VER_MINOR=0
    ESP_LCD_GC9A01_VER_PATCH=4
)