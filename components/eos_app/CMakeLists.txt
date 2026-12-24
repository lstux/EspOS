idf_component_register(
    SRCS "eos_apps.c" "eos_app_symbols.c"
    INCLUDE_DIRS "include"
    REQUIRES eos_core
    PRIV_REQUIRES elf_loader eos_net eos_display eos_gpio eos_input app_update esp_partition esp_timer freertos)
