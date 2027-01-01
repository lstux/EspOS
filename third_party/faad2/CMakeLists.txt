# Only built with the sound of EspOS
if(CONFIG_EOS_AUDIO)
    file(GLOB sources "libfaad/*.c")
endif()
idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "libfaad")
if(CONFIG_EOS_AUDIO)
    # -O2: decoding must stay ahead of the sound. Its warnings are left to its authors.
    target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -w -fsigned-char)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE STDC_HEADERS=1 HAVE_STDLIB_H=1 HAVE_STRING_H=1 HAVE_STRINGS_H=1
        HAVE_INTTYPES_H=1 HAVE_STDINT_H=1 HAVE_SYS_TYPES_H=1 HAVE_SYS_STAT_H=1 HAVE_UNISTD_H=1 HAVE_MEMCPY=1 HAVE_LRINTF=1
        PACKAGE_VERSION="2.11.4")
endif()
