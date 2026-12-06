file(GLOB_RECURSE SRCS "*.c")

idf_component_register(
    SRCS ${SRCS}
    INCLUDE_DIRS "." "bsp" "os" "apps" "fonts" "debug"
    REQUIRES
        esp_driver_gpio esp_driver_spi esp_driver_i2c esp_driver_i2s esp_driver_sdspi
        esp_lcd esp_timer esp_pm nvs_flash fatfs sdmmc vfs mbedtls esp_driver_usb_serial_jtag
)

# LVGL fonts are generated sources, keep warnings quiet for them
set_source_files_properties(${SRCS} PROPERTIES COMPILE_OPTIONS "-Wno-unused-function")
