set(sources "eos_bt.c")
if(CONFIG_BT_NIMBLE_ENABLED)
    list(APPEND sources "eos_bt_radio.c" "eos_hid.c")
elseif(CONFIG_EOS_BOARD_QEMU)
    list(APPEND sources "eos_bt_qemu.c" "eos_hid.c")
endif()
idf_build_get_property(target IDF_TARGET)
if(target STREQUAL "esp32p4")
    set(radio esp_hosted)
endif()
idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS "include"
    PRIV_REQUIRES bt eos_core eos_input ${radio})
