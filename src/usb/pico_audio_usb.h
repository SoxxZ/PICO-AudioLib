/*
 * PICOAudioLib - USB Audio Class 2 (UAC2) mono headset bridge for TinyUSB
 *
 * The library owns the TinyUSB audio callbacks (clock, mute/volume feature
 * unit, streaming interface tracking) and the host->device audio task.
 * The application owns the USB descriptors: include "tusb.h" BEFORE this
 * header in the file that builds the configuration descriptor, then use
 * PICO_AUDIO_USB_HEADSET_MONO_DESCRIPTOR() inside the descriptor array.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef PICO_AUDIO_USB_H_
#define PICO_AUDIO_USB_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Only supported UAC2 sample rate. */
#define PICO_AUDIO_USB_SAMPLE_RATE 48000u

/* UAC2 entity IDs used by the descriptor macro and the control callbacks. */
#define PICO_AUDIO_USB_ENTITY_CLOCK               0x04
#define PICO_AUDIO_USB_ENTITY_SPK_INPUT_TERMINAL  0x01
#define PICO_AUDIO_USB_ENTITY_SPK_FEATURE_UNIT    0x02
#define PICO_AUDIO_USB_ENTITY_SPK_OUTPUT_TERMINAL 0x03
#define PICO_AUDIO_USB_ENTITY_MIC_INPUT_TERMINAL  0x11
#define PICO_AUDIO_USB_ENTITY_MIC_OUTPUT_TERMINAL 0x13

/**
 * Callbacks into the application audio path, all optional.
 *
 * The speaker path (host -> device) calls on_tx_sample() for every received
 * sample. When the USB stream has a gap, pico_audio_usb_task() keeps feeding
 * the last real sample as long as tx_ready() returns true, so the output
 * keeps running at its own clock instead of inserting zero holes.
 */
typedef struct {
    uint8_t itf_speaker;    /**< interface number of the speaker streaming interface */
    uint8_t itf_microphone; /**< interface number of the microphone streaming interface */
    void (*on_tx_sample)(int16_t sample, void *ctx); /**< consume one speaker sample */
    bool (*tx_ready)(void *ctx);                     /**< true if the sink can take a sample */
    void (*on_stream_state)(bool speaker_streaming, bool mic_streaming, void *ctx); /**< optional */
    void *ctx;              /**< opaque pointer passed to every callback */
} pico_audio_usb_config_t;

/**
 * Install the UAC2 configuration. Call once before tusb_init().
 * The config struct is copied; it does not need to stay alive.
 */
void pico_audio_usb_init(const pico_audio_usb_config_t *config);

/**
 * Audio task: drain every packet the host sent (more than one after main-loop
 * jitter), hand the samples to on_tx_sample(), and keep the sink fed from the
 * last sample while idle. Call from the main loop after tud_task().
 */
void pico_audio_usb_task(void);

/** True while the host has the speaker streaming interface enabled (alt != 0). */
bool pico_audio_usb_speaker_streaming(void);
/** True while the host has the microphone streaming interface enabled (alt != 0). */
bool pico_audio_usb_mic_streaming(void);

/** True if the host muted the speaker (UAC2 feature unit, master channel). */
bool pico_audio_usb_muted(void);

/**
 * Speaker volume as linear gain in Q16 (0 = silence, 65535 = 0 dB), with mute
 * already folded in. Driven by the UAC2 feature unit (master channel).
 */
uint16_t pico_audio_usb_volume_q16(void);

/** Raw UAC2 speaker volume of the master channel in 1/256 dB (0 = 0 dB). */
int16_t pico_audio_usb_volume_db_q8(void);

/* ---------------------------------------------------------------------- */
/* Descriptor for a UAC2 mono headset (speaker OUT + microphone IN) built  */
/* from TinyUSB's TUD_AUDIO_DESC_* macros. This is the same layout used by */
/* the PICO-Diginterface firmware.                                         */
/* ---------------------------------------------------------------------- */

#define PICO_AUDIO_USB_HEADSET_MONO_DESC_LEN (     \
    TUD_AUDIO_DESC_IAD_LEN                         \
    + TUD_AUDIO_DESC_STD_AC_LEN                    \
    + TUD_AUDIO_DESC_CS_AC_LEN                     \
    + TUD_AUDIO_DESC_CLK_SRC_LEN                   \
    + TUD_AUDIO_DESC_INPUT_TERM_LEN                \
    + TUD_AUDIO_DESC_FEATURE_UNIT_ONE_CHANNEL_LEN  \
    + TUD_AUDIO_DESC_OUTPUT_TERM_LEN               \
    + TUD_AUDIO_DESC_INPUT_TERM_LEN                \
    + TUD_AUDIO_DESC_OUTPUT_TERM_LEN               \
    + TUD_AUDIO_DESC_STD_AS_INT_LEN                \
    + TUD_AUDIO_DESC_STD_AS_INT_LEN                \
    + TUD_AUDIO_DESC_CS_AS_INT_LEN                 \
    + TUD_AUDIO_DESC_TYPE_I_FORMAT_LEN             \
    + TUD_AUDIO_DESC_STD_AS_ISO_EP_LEN             \
    + TUD_AUDIO_DESC_CS_AS_ISO_EP_LEN              \
    + TUD_AUDIO_DESC_STD_AS_INT_LEN                \
    + TUD_AUDIO_DESC_STD_AS_INT_LEN                \
    + TUD_AUDIO_DESC_CS_AS_INT_LEN                 \
    + TUD_AUDIO_DESC_TYPE_I_FORMAT_LEN             \
    + TUD_AUDIO_DESC_STD_AS_ISO_EP_LEN             \
    + TUD_AUDIO_DESC_CS_AS_ISO_EP_LEN)

/**
 * _stridx: string index of the audio control interface
 * _itf_ac: interface number of the audio control interface
 * _itf_spk: interface number of the speaker streaming interface (alt 0 / alt 1)
 * _itf_mic: interface number of the microphone streaming interface (alt 0 / alt 1)
 * _epout: speaker OUT endpoint address (without direction bit)
 * _epin: microphone IN endpoint address, with the IN bit (0x80) already set
 *
 * The configuration must reserve three consecutive interface slots starting
 * at _itf_ac for the audio function.
 */
#define PICO_AUDIO_USB_HEADSET_MONO_DESCRIPTOR(_stridx, _itf_ac, _itf_spk, _itf_mic, _epout, _epin) \
    TUD_AUDIO_DESC_IAD(_itf_ac, 0x03, 0x00), \
    TUD_AUDIO_DESC_STD_AC(_itf_ac, 0x00, _stridx), \
    TUD_AUDIO_DESC_CS_AC(0x0200, AUDIO_FUNC_HEADSET, \
        TUD_AUDIO_DESC_CLK_SRC_LEN \
        + TUD_AUDIO_DESC_FEATURE_UNIT_ONE_CHANNEL_LEN \
        + TUD_AUDIO_DESC_INPUT_TERM_LEN \
        + TUD_AUDIO_DESC_OUTPUT_TERM_LEN \
        + TUD_AUDIO_DESC_INPUT_TERM_LEN \
        + TUD_AUDIO_DESC_OUTPUT_TERM_LEN, \
        AUDIO_CS_AS_INTERFACE_CTRL_LATENCY_POS), \
    TUD_AUDIO_DESC_CLK_SRC(PICO_AUDIO_USB_ENTITY_CLOCK, 3, 7, 0x00, 0x00), \
    TUD_AUDIO_DESC_INPUT_TERM(PICO_AUDIO_USB_ENTITY_SPK_INPUT_TERMINAL, \
        AUDIO_TERM_TYPE_USB_STREAMING, 0x00, PICO_AUDIO_USB_ENTITY_CLOCK, \
        1, \
        AUDIO_CHANNEL_CONFIG_NON_PREDEFINED, 0x00, 0, 0x00), \
    TUD_AUDIO_DESC_FEATURE_UNIT_ONE_CHANNEL(PICO_AUDIO_USB_ENTITY_SPK_FEATURE_UNIT, \
        PICO_AUDIO_USB_ENTITY_SPK_INPUT_TERMINAL, \
        (AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_MUTE_POS \
         | AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_VOLUME_POS), \
        (AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_MUTE_POS \
         | AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_VOLUME_POS), \
        0x00), \
    TUD_AUDIO_DESC_OUTPUT_TERM(PICO_AUDIO_USB_ENTITY_SPK_OUTPUT_TERMINAL, \
        AUDIO_TERM_TYPE_OUT_HEADPHONES, 0x00, \
        PICO_AUDIO_USB_ENTITY_SPK_FEATURE_UNIT, PICO_AUDIO_USB_ENTITY_CLOCK, 0x0000, 0x00), \
    TUD_AUDIO_DESC_INPUT_TERM(PICO_AUDIO_USB_ENTITY_MIC_INPUT_TERMINAL, \
        AUDIO_TERM_TYPE_IN_GENERIC_MIC, 0x00, PICO_AUDIO_USB_ENTITY_CLOCK, \
        1, \
        AUDIO_CHANNEL_CONFIG_NON_PREDEFINED, 0x00, 0, 0x00), \
    TUD_AUDIO_DESC_OUTPUT_TERM(PICO_AUDIO_USB_ENTITY_MIC_OUTPUT_TERMINAL, \
        AUDIO_TERM_TYPE_USB_STREAMING, 0x00, \
        PICO_AUDIO_USB_ENTITY_MIC_INPUT_TERMINAL, PICO_AUDIO_USB_ENTITY_CLOCK, 0x0000, 0x00), \
    TUD_AUDIO_DESC_STD_AS_INT(_itf_spk, 0x00, 0x00, 0x00), \
    TUD_AUDIO_DESC_STD_AS_INT(_itf_spk, 0x01, 0x01, 0x00), \
    TUD_AUDIO_DESC_CS_AS_INT(PICO_AUDIO_USB_ENTITY_SPK_INPUT_TERMINAL, \
        AUDIO_CTRL_NONE, AUDIO_FORMAT_TYPE_I, \
        AUDIO_DATA_FORMAT_TYPE_I_PCM, \
        1, \
        AUDIO_CHANNEL_CONFIG_NON_PREDEFINED, 0x00), \
    TUD_AUDIO_DESC_TYPE_I_FORMAT(2, 16), \
    TUD_AUDIO_DESC_STD_AS_ISO_EP(_epout, \
        (uint8_t)(TUSB_XFER_ISOCHRONOUS | TUSB_ISO_EP_ATT_ADAPTIVE | TUSB_ISO_EP_ATT_DATA), \
        TUD_AUDIO_EP_SIZE(PICO_AUDIO_USB_SAMPLE_RATE, 2, 1), \
        0x01), \
    TUD_AUDIO_DESC_CS_AS_ISO_EP( \
        AUDIO_CS_AS_ISO_DATA_EP_ATT_NON_MAX_PACKETS_OK, \
        AUDIO_CTRL_NONE, \
        AUDIO_CS_AS_ISO_DATA_EP_LOCK_DELAY_UNIT_MILLISEC, 0x0001), \
    TUD_AUDIO_DESC_STD_AS_INT(_itf_mic, 0x00, 0x00, 0x00), \
    TUD_AUDIO_DESC_STD_AS_INT(_itf_mic, 0x01, 0x01, 0x00), \
    TUD_AUDIO_DESC_CS_AS_INT(PICO_AUDIO_USB_ENTITY_MIC_OUTPUT_TERMINAL, \
        AUDIO_CTRL_NONE, AUDIO_FORMAT_TYPE_I, \
        AUDIO_DATA_FORMAT_TYPE_I_PCM, \
        1, \
        AUDIO_CHANNEL_CONFIG_NON_PREDEFINED, 0x00), \
    TUD_AUDIO_DESC_TYPE_I_FORMAT(2, 16), \
    TUD_AUDIO_DESC_STD_AS_ISO_EP(_epin, \
        (uint8_t)(TUSB_XFER_ISOCHRONOUS | TUSB_ISO_EP_ATT_ASYNCHRONOUS | TUSB_ISO_EP_ATT_DATA), \
        TUD_AUDIO_EP_SIZE(PICO_AUDIO_USB_SAMPLE_RATE, 2, 1), \
        0x01), \
    TUD_AUDIO_DESC_CS_AS_ISO_EP( \
        AUDIO_CS_AS_ISO_DATA_EP_ATT_NON_MAX_PACKETS_OK, \
        AUDIO_CTRL_NONE, \
        AUDIO_CS_AS_ISO_DATA_EP_LOCK_DELAY_UNIT_UNDEFINED, 0x0000)

#ifdef __cplusplus
}
#endif

#endif /* PICO_AUDIO_USB_H_ */
