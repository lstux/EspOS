if(CONFIG_EOS_DISPLAY)
    set(sources "eos_display.c" "eos_panel_ili9342.c" "eos_panel_qemu.c")
endif()
idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS "include"
    REQUIRES lvgl
    PRIV_REQUIRES eos_core esp_lcd esp_driver_gpio esp_driver_ledc esp_driver_spi esp_timer heap)
