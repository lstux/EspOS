# The page is in English. For another language, its dictionary (lang/<code>.json) replaces the
# placeholder /*EOS_LANG*/{} of index.html in a copy, which is the one embedded.
# (ESP-IDF first reads this file only to list the dependencies: nothing is generated then.)
set(page "${CMAKE_CURRENT_BINARY_DIR}/index.html")
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    set(dictionary "{}")
    if(CONFIG_EOS_LANGUAGE_FR)
        set(dictionary_file "${COMPONENT_DIR}/lang/fr.json")
        file(READ "${dictionary_file}" dictionary)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${dictionary_file}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${COMPONENT_DIR}/index.html")
    file(READ "${COMPONENT_DIR}/index.html" html)
    string(FIND "${html}" "/*EOS_LANG*/{}" placeholder)
    if(placeholder EQUAL -1)
        message(FATAL_ERROR "index.html has lost its /*EOS_LANG*/{} placeholder")
    endif()
    string(REPLACE "/*EOS_LANG*/{}" "${dictionary}" html "${html}")
    file(WRITE "${page}" "${html}")
endif()

idf_component_register(
    SRCS "eos_web.c" "eos_web_files.c" "eos_web_apps.c" "eos_web_system.c"
    INCLUDE_DIRS "include"
    EMBED_TXTFILES "${page}"
    REQUIRES esp_common
    PRIV_REQUIRES eos_core eos_net eos_gpio eos_app eos_shell esp_http_server json mbedtls freertos)
