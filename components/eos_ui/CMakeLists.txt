if(CONFIG_EOS_DISPLAY)
    set(sources "eos_ui.c" "eos_ui_screens.c" "eos_ui_keyboard.c" "eos_term.c" "eos_term_shell.c" "fonts/eos_font_text.c" "fonts/eos_font_mono.c")
endif()
idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS "include"
    PRIV_REQUIRES console eos_app eos_core eos_display eos_input eos_net eos_shell freertos)
