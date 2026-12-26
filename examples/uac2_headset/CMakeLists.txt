cmake_minimum_required(VERSION 3.19)

if (NOT TARGET pico_audio)
    # Standalone example build: bring up the SDK, then add the library
    include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/pico_sdk_import.cmake)
    project(uac2_headset C CXX ASM)
    pico_sdk_init()
    add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../.. ${CMAKE_BINARY_DIR}/PICOAudioLib)
endif()

# tusb_config.h lives in this directory; pico_audio_usb.c includes tusb.h,
# which pulls it in, so the bridge library must be compiled with this path.
target_include_directories(pico_audio_usb PRIVATE ${CMAKE_CURRENT_LIST_DIR})

add_executable(uac2_headset
    main.c
    usb_descriptors.c
)
target_include_directories(uac2_headset PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(uac2_headset PRIVATE pico_audio_usb tinyusb_board pico_stdlib)
pico_add_extra_outputs(uac2_headset)
