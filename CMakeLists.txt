cmake_minimum_required(VERSION 3.19)

if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(PICOAUDIOLIB_STANDALONE ON)
    # Must be included before project() so the Pico SDK can pick the toolchain
    include(${CMAKE_CURRENT_LIST_DIR}/cmake/pico_sdk_import.cmake)
else()
    set(PICOAUDIOLIB_STANDALONE OFF)
endif()

project(PICOAudioLib C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if (PICOAUDIOLIB_STANDALONE)
    pico_sdk_init()
endif()

option(PICOAUDIOLIB_BUILD_EXAMPLES "Build the example programs" ${PICOAUDIOLIB_STANDALONE})
option(PICOAUDIOLIB_BUILD_USB "Build the pico_audio_usb TinyUSB UAC2 bridge target" ON)
option(PICOAUDIOLIB_PATCH_TINYUSB
    "Patch the TinyUSB RP2040 driver bundled in the Pico SDK (required for stable UAC2 start/stop on TinyUSB 0.18.0)" ON)

add_subdirectory(src)

if (PICOAUDIOLIB_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
