set(srcs "eos_net.c" "eos_wifi.c" "eos_password.c" "eos_http.c")
if(CONFIG_EOS_BOARD_QEMU)
    list(APPEND srcs "eos_net_qemu.c")
endif()
idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include"
    REQUIRES eos_core
    PRIV_REQUIRES mdns esp_http_client mbedtls esp_wifi esp_netif esp_event esp_eth esp_timer esp_hw_support lwip nvs_flash)
