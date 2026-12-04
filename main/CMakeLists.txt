idf_component_register(
    SRCS "app_main.c" "cfg_table.c"
    INCLUDE_DIRS "."
    REQUIRES
        rd_adapters
        rd_presentation
        rd_interface
        rd_core
        rd_shared
        nvs_flash
        esp_partition
        esp_timer
        console
        esp_driver_usb_serial_jtag
)