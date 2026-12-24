idf_component_register(
    SRCS "eos_input.c" "eos_keymap.c" "eos_face.c" "eos_touch.c" "eos_mouse.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES eos_core esp_driver_gpio esp_driver_i2c esp_timer)
