# LVGL is only compiled for boards that have a display
if(CONFIG_EOS_DISPLAY)
    file(GLOB_RECURSE sources src/*.c)
endif()
idf_component_register(SRCS ${sources} INCLUDE_DIRS "." "src" "include" PRIV_REQUIRES esp_timer log)
if(CONFIG_EOS_DISPLAY)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC LV_CONF_INCLUDE_SIMPLE)
endif()
