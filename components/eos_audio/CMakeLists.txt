if(CONFIG_EOS_AUDIO)
    set(srcs "eos_audio.c" "eos_player.c" "eos_mp4.c" "eos_spectrum.c")
endif()
idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "../../third_party/minimp3"
    REQUIRES esp_common
    PRIV_REQUIRES faad2 eos_core esp_http_client mbedtls esp_driver_i2s esp_driver_i2c esp_driver_gpio freertos)
