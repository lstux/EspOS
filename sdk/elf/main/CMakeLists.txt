file(GLOB sources "$ENV{EOS_APP_DIR}/*.c")
idf_component_register(SRCS ${sources} INCLUDE_DIRS "../../../components/eos_display/include" "../../../components/eos_core/include" "../../../components/eos_gpio/include" "../../../components/eos_input/include" "../../../components/eos_net/include")
target_compile_definitions(${COMPONENT_LIB} PRIVATE EOS_APP_ELF)
