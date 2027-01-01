idf_component_register(
    SRCS "eos_core.c" "eos_config.c" "eos_fs.c" "eos_path.c" "eos_board.c" "eos_battery.c" "eos_battery_curve.c" "eos_turn.c" "eos_standalone.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common esp_driver_i2c
    PRIV_REQUIRES nvs_flash esp_adc littlefs fatfs vfs sdmmc esp_driver_sdspi esp_driver_sdmmc
                  esp_driver_spi esp_driver_gpio esp_driver_usb_serial_jtag esp_partition app_update spi_flash esp_app_format esp_timer esp_hw_support)

# Gives every program a working directory, and a "/" that lists the mounted file systems.
# See eos_path.c.
foreach(fn fopen open stat mkdir rename remove unlink rmdir chdir getcwd opendir readdir closedir)
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${fn}")
endforeach()

# eos_fs.c tries a failed writing to the SD card again
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=sdmmc_write_sectors")
