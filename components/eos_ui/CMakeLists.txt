if(CONFIG_EOS_DISPLAY)
    set(sources "eos_ui.c" "eos_ui_boot.c" "eos_ui_home.c" "eos_ui_places.c" "eos_slots.c" "eos_ui_theme.c" "eos_ui_wallpaper.c" "eos_ui_widgets.c" "eos_ui_screens.c" "eos_ui_keyboard.c" "eos_ui_bluetooth.c" "eos_ui_calibrate.c" "eos_ui_files.c" "eos_ui_gpio.c" "eos_ui_edit.c" "eos_ui_calc.c" "eos_calc.c" "eos_ui_paint.c" "eos_paint.c" "eos_term.c" "eos_term_shell.c")
    if(NOT CONFIG_EOS_UI_HUGE)         # an app of the store on the large displays
        list(APPEND sources "eos_ui_mines.c" "eos_mines.c")
    endif()
    if(CONFIG_EOS_AUDIO)
        list(APPEND sources "eos_ui_media.c" "eos_ui_alarm.c" "eos_alarm.c" "eos_ui_visual.c" "eos_ui_music.c" "eos_ui_radio.c" "eos_stations.c" "eos_ui_podcasts.c" "eos_rss.c" "eos_ui_art.c" "eos_art.c")
    endif()
    if(CONFIG_EOS_UPDATE)
        list(APPEND sources "eos_ui_update.c")
    endif()
    # The picture viewer, for the large displays only: the small boards have no room for it
    if(CONFIG_EOS_UI_HUGE)
        list(APPEND sources "eos_ui_images.c" "eos_ui_store.c" "eos_picture.c")
    endif()
endif()
idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "../../third_party/stb"
    PRIV_REQUIRES console json eos_app eos_audio esp_http_client mbedtls eos_bt eos_core eos_display eos_gpio eos_input eos_net eos_shell esp_driver_gpio freertos)
if(CONFIG_EOS_DISPLAY AND CONFIG_EOS_AUDIO)
    set_source_files_properties(eos_art.c PROPERTIES COMPILE_OPTIONS "-O2;-w")
endif()
