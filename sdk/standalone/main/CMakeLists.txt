file(GLOB sources "$ENV{EOS_APP_DIR}/*.c")
idf_component_register(SRCS ${sources} PRIV_REQUIRES eos_core eos_display eos_gpio eos_input esp_timer eos_net)
get_filename_component(app_name $ENV{EOS_APP_DIR} NAME)
target_compile_definitions(${COMPONENT_LIB} PRIVATE EOS_APP_NAME="${app_name}")
