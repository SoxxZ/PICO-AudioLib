add_library(pico_audio STATIC
    pico_audio_pdm.c
    pico_audio_adc.c
    pico_audio_adc_correction.c
)

pico_generate_pio_header(pico_audio ${CMAKE_CURRENT_LIST_DIR}/pico_audio_pdm.pio)

target_include_directories(pico_audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pico_audio PUBLIC
    pico_stdlib
    hardware_adc
    hardware_dma
    hardware_pio
)
target_compile_options(pico_audio PRIVATE -Wall -Wextra)

if (TARGET tinyusb_device AND PICOAUDIOLIB_BUILD_USB)
    add_library(pico_audio_usb STATIC
        usb/pico_audio_usb.c
    )

    target_include_directories(pico_audio_usb PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/usb)
    target_link_libraries(pico_audio_usb PUBLIC
        pico_audio
        tinyusb_device
        m
    )
    target_compile_options(pico_audio_usb PRIVATE -Wall -Wextra)

    # The application provides tusb_config.h. Either set
    # PICOAUDIOLIB_TUSB_CONFIG_DIR before add_subdirectory(PICOAudioLib) or add
    # target_include_directories(pico_audio_usb PRIVATE <dir>) afterwards.
    if (DEFINED PICOAUDIOLIB_TUSB_CONFIG_DIR)
        target_include_directories(pico_audio_usb PRIVATE ${PICOAUDIOLIB_TUSB_CONFIG_DIR})
    endif()

    if (PICOAUDIOLIB_PATCH_TINYUSB)
        # Patch the TinyUSB RP2040 driver bundled with the Pico SDK (TinyUSB 0.18.0).
        #
        # The critical fix is the DPRAM allocator. The SDK's allocator only bumps a
        # pointer forward and never frees per endpoint, so every UAC2 alt-setting cycle
        # (host starting/stopping audio) leaks DPRAM until the allocator's hard_assert
        # trips and the ISO endpoints hang on SET_INTERFACE. The replacement uses a
        # 64-block bitmap with per-endpoint free. It also brings in the newer
        # state-machine transfer engine from upstream master (PR tinyusb#1802).
        #
        # Do not delete this patch: without it the UAC2 mic/speaker streams fail as
        # soon as audio is started/stopped a few times. Revisit only once a released
        # TinyUSB (> 0.18.0) contains the fix; then prefer an external TinyUSB with
        # PICO_TINYUSB_PATH over copying files into the SDK.
        # See: https://github.com/hathach/tinyusb/issues/3213
        set(TINYUSB_PORT_DIR "${PICO_SDK_PATH}/lib/tinyusb/src/portable/raspberrypi/rp2040")
        set(PICOAUDIOLIB_PATCH_DIR "${CMAKE_CURRENT_LIST_DIR}/../patches")

        foreach(patch_file dcd_rp2040.c rp2040_usb.c rp2040_usb.h)
            if (EXISTS "${TINYUSB_PORT_DIR}/${patch_file}")
                configure_file(
                    "${PICOAUDIOLIB_PATCH_DIR}/${patch_file}"
                    "${TINYUSB_PORT_DIR}/${patch_file}"
                    COPYONLY
                )
                message(STATUS "PICOAudioLib: patched TinyUSB ${patch_file}")
            else()
                message(WARNING "PICOAudioLib: ${TINYUSB_PORT_DIR}/${patch_file} not found, patch not applied")
            endif()
        endforeach()
    endif()
else()
    message(STATUS "PICOAudioLib: TinyUSB not available or PICOAUDIOLIB_BUILD_USB=OFF, skipping pico_audio_usb")
endif()
