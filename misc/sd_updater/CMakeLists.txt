# Draftling SD card updater: a small app in its own flash slot for
# boards whose flash holds one Draftling slot only (the Zerowriter
# Ink). Draftling stores an update on the SD card and restarts into
# this app, which writes it into Draftling's slot -- or installs the
# device maker's original firmware. See README.md.
#
# Built by the Draftling build (components/fw_update/CMakeLists.txt,
# CONFIG_DRAFTLING_FW_UPDATE_STAGED) and embedded in the Draftling
# image, which writes it into its slot when needed; the board comes in
# as SDUP_BOARD (the Draftling preset name), selecting
# sdkconfig.defaults.<board>.
cmake_minimum_required(VERSION 3.16)
set(PROJECT_VER "1.0.0")

if(NOT SDUP_BOARD)
    message(FATAL_ERROR "sd_updater: pass -DSDUP_BOARD=<board> (a Draftling preset name)")
endif()
set(_defaults "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.${SDUP_BOARD}")
if(NOT EXISTS "${_defaults}")
    message(FATAL_ERROR "sd_updater: no ${_defaults}")
endif()
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${_defaults}")

# Only what main needs.
set(COMPONENTS main)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(sd_updater)
