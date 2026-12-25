# Draftling factory reset for ESP32-S3 boards: erases the flash region
# that holds every Draftling setting (the NVS partition), then reports
# on the serial console. Flash Draftling again afterwards. See
# README.md.
cmake_minimum_required(VERSION 3.16)
set(PROJECT_VER "1.0.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(s3_factory_reset)
