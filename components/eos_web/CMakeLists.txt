idf_component_register(
    SRCS "eos_web.c" "eos_web_files.c" "eos_web_apps.c" "eos_web_system.c"
    INCLUDE_DIRS "include"
    EMBED_TXTFILES "index.html"
    REQUIRES esp_common
    PRIV_REQUIRES eos_core eos_net eos_gpio eos_app eos_shell esp_http_server json mbedtls freertos)
