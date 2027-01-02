idf_component_register(
    SRCS "eos_gpio.c" "eos_header.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES eos_core esp_driver_gpio esp_driver_ledc esp_hw_support soc freertos)
