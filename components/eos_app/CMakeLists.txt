set(sources "eos_apps.c" "eos_app_symbols.c" "eos_store.c")
if(CONFIG_EOS_UI_HUGE)
    list(APPEND sources "eos_app_symbols_lv.c")     # LVGL for the apps
endif()
if(CONFIG_EOS_UPDATE)
    list(APPEND sources "eos_update.c" "eos_versions.c")     # updates over the network
endif()
idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS "include"
    REQUIRES eos_core
    PRIV_REQUIRES elf_loader json mbedtls esp_http_client eos_net eos_display eos_gpio eos_input app_update esp_partition esp_timer freertos)

# The store's catalog is the board's own: tools/build.sh says which
if(NOT EOS_BOARD_ID)
    set(EOS_BOARD_ID "unknown")
endif()
set_source_files_properties(eos_store.c PROPERTIES COMPILE_DEFINITIONS "EOS_BOARD_ID=\"${EOS_BOARD_ID}\"")
if(CONFIG_EOS_UPDATE)
    set_source_files_properties(eos_update.c PROPERTIES COMPILE_DEFINITIONS "EOS_BOARD_ID=\"${EOS_BOARD_ID}\"")
endif()
