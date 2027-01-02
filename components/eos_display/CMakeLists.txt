if(CONFIG_EOS_DISPLAY)
    set(sources "eos_display.c" "eos_panel_lcd.c" "eos_panel_qemu.c" "eos_panel_dsi.c" "eos_gfx.c"
        "fonts/eos_font_text.c" "fonts/eos_font_big.c" "fonts/eos_font_mono.c" "fonts/eos_font_icons.c")
    if(CONFIG_EOS_UI_HUGE)
        list(APPEND sources "fonts/eos_font_text_huge.c" "fonts/eos_font_big_huge.c" "fonts/eos_font_clock_huge.c"
            "fonts/eos_font_mono_huge.c" "fonts/eos_font_icons_huge.c"
            "eos_lv.c")
    endif()
else()
    set(sources "eos_gfx_none.c")
endif()
idf_build_get_property(target IDF_TARGET)
if(target STREQUAL "esp32p4")
    set(p4 esp_driver_ppa)        # the pixel accelerator, for eos_gfx_frame()
endif()
idf_component_register(
    SRCS ${sources} "eos_image.c"
    INCLUDE_DIRS "include" "fonts"
    REQUIRES lvgl
    PRIV_REQUIRES eos_core esp_rom eos_input esp_lcd esp_driver_gpio esp_driver_ledc esp_driver_spi esp_timer heap esp_mm esp_hw_support soc ${p4})
