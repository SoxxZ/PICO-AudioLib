cmake_minimum_required(VERSION 3.19)

if (NOT TARGET pico_audio)
    # Standalone example build: bring up the SDK, then add the library
    set(PICOAUDIOLIB_BUILD_USB OFF)
    include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/pico_sdk_import.cmake)
    project(pdm_tone C CXX ASM)
    pico_sdk_init()
    add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../.. ${CMAKE_BINARY_DIR}/PICOAudioLib)
endif()

add_executable(pdm_tone main.c)
target_link_libraries(pdm_tone PRIVATE pico_audio pico_stdlib)
pico_add_extra_outputs(pdm_tone)
