# Builds the app in $EOS_APP_DIR as an ELF module. See tools/build.sh.
cmake_minimum_required(VERSION 3.16)
set(COMPONENTS main)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
get_filename_component(app_name $ENV{EOS_APP_DIR} NAME)
project(${app_name})
include(../../third_party/elf_loader/elf_loader.cmake)
project_elf(${app_name})
