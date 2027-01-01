if(CONFIG_EOS_DISPLAY)
    set(sources "eos_ui.c" "eos_ui_home.c" "eos_ui_theme.c" "eos_ui_wallpaper.c" "eos_ui_widgets.c" "eos_ui_screens.c" "eos_ui_keyboard.c" "eos_ui_bluetooth.c" "eos_ui_calibrate.c" "eos_ui_files.c" "eos_ui_gpio.c" "eos_ui_edit.c" "eos_ui_calc.c" "eos_calc.c" "eos_ui_mines.c" "eos_mines.c" "eos_ui_paint.c" "eos_paint.c" "eos_term.c" "eos_term_shell.c")
    if(CONFIG_EOS_AUDIO)
        list(APPEND sources "eos_ui_music.c" "eos_ui_radio.c" "eos_stations.c")
    endif()
    # The picture viewer, for the large displays only: the small boards have no room for it
    if(CONFIG_EOS_UI_HUGE)
        list(APPEND sources "eos_ui_images.c" "eos_picture.c")
    endif()
endif()
idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS "include"
    PRIV_REQUIRES console eos_app eos_audio eos_bt eos_core eos_display eos_gpio eos_input eos_net eos_shell esp_driver_gpio freertos)
