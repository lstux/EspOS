idf_component_register(
    SRCS "eos_web.c"
    INCLUDE_DIRS "include"
    EMBED_TXTFILES "index.html"
    REQUIRES esp_common
    PRIV_REQUIRES eos_core eos_net esp_http_server json mbedtls freertos)
