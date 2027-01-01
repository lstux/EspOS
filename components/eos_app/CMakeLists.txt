set(sources "eos_apps.c" "eos_app_symbols.c")
if(CONFIG_EOS_UI_HUGE)
    list(APPEND sources "eos_app_symbols_lv.c")     # LVGL for the apps
endif()
idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS "include"
    REQUIRES eos_core
    PRIV_REQUIRES elf_loader json eos_net eos_display eos_gpio eos_input app_update esp_partition esp_timer freertos)
