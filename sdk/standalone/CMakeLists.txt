# Builds the app in $EOS_APP_DIR as an image that embeds the EspOS services. See tools/build.sh.
cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS ../../third_party ../../components)
set(COMPONENTS main cmake_utilities)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
get_filename_component(app_name $ENV{EOS_APP_DIR} NAME)
project(${app_name})
