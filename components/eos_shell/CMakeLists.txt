file(GLOB unix_cmds "breezybox/*.c")
if(CONFIG_EOS_UPDATE)
    list(APPEND unix_cmds "eos_commands_update.c")
endif()
idf_component_register(
    SRCS "eos_shell.c" "eos_exec.c" "eos_commands.c" "eos_commands_system.c" "eos_commands_wget.c" "eos_commands_net.c" "eos_commands_sound.c" "eos_commands_store.c" ${unix_cmds}
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "." "breezybox"
    REQUIRES eos_core
    PRIV_REQUIRES console eos_app eos_bt eos_net eos_gpio eos_input eos_audio esp_driver_uart esp_driver_usb_serial_jtag heap esp_system esp_netif lwip esp_timer)
set_source_files_properties(${unix_cmds} PROPERTIES COMPILE_OPTIONS "-Wno-format-truncation")
