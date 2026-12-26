/*
 * PICOAudioLib - PDM audio output for the RP2040
 *
 * 2nd-order sigma-delta modulator running in software at 32 bits per sample
 * (48 kHz * 32 = 1.536 MHz bitstream), shifted out by a one-instruction PIO
 * program. Intended to drive a simple RC low-pass followed by the radio's
 * audio input.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef PICO_AUDIO_PDM_H_
#define PICO_AUDIO_PDM_H_

#include <stdbool.h>
#include <stdint.h>
#include "hardware/pio.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Fixed sample rate of the whole library. */
#define PICO_AUDIO_SAMPLE_RATE 48000u
/** PDM bits emitted per sample (oversampling ratio of the sigma-delta). */
#define PICO_AUDIO_PDM_OSR 32u
/** PDM bit clock: 48 kHz * 32 = 1.536 MHz. */
#define PICO_AUDIO_PDM_BITRATE (PICO_AUDIO_SAMPLE_RATE * PICO_AUDIO_PDM_OSR)
/** Pass as sm to let the driver claim any free state machine of the PIO. */
#define PICO_AUDIO_PDM_SM_AUTO 0xFFu
/** Full-scale linear gain (Q16). */
#define PICO_AUDIO_PDM_VOLUME_MAX 65535u

/** Configuration passed to pico_audio_pdm_init(). */
typedef struct {
    PIO pio;     /**< pio0 or pio1 */
    uint8_t sm;  /**< 0..3, or PICO_AUDIO_PDM_SM_AUTO */
    uint8_t pin; /**< GPIO that outputs the PDM bitstream */
} pico_audio_pdm_config_t;

/** Per-instance state. Declare one of these (static or global) per PDM output. */
typedef struct pico_audio_pdm {
    PIO pio;
    uint sm;
    uint pin;
    uint program_offset;
    bool enabled;
    bool muted;
    bool tx_boost;
    uint16_t volume; /**< linear gain, Q16 (65535 = 0 dB) */
    int32_t sdm[2];  /**< 2nd-order sigma-delta integrator state */
} pico_audio_pdm_t;

/**
 * Configure a PIO state machine and start emitting the PDM idle stream.
 *
 * The state machine is clocked from clk_sys so the bit rate is exactly
 * PICO_AUDIO_PDM_BITRATE (1.536 MHz) for the current system clock.
 *
 * @return true on success, false if no state machine/program slot was free.
 */
bool pico_audio_pdm_init(pico_audio_pdm_t *pdm, const pico_audio_pdm_config_t *config);

/** Stop the state machine and release the PIO state machine and program. */
void pico_audio_pdm_deinit(pico_audio_pdm_t *pdm);

/**
 * Convert one int16 sample to a 32-bit PDM word and push it to the PIO FIFO.
 * Blocks while the FIFO is full (8 words deep with the FIFO joined for TX).
 * Applies mute, volume and TX boost before modulating.
 */
void pico_audio_pdm_write(pico_audio_pdm_t *pdm, int16_t sample);

/**
 * Non-blocking variant of pico_audio_pdm_write(): returns false immediately
 * (without touching the sigma-delta state) when the FIFO is full.
 */
bool pico_audio_pdm_try_write(pico_audio_pdm_t *pdm, int16_t sample);

/** True when the PIO FIFO has room for another sample. */
bool pico_audio_pdm_is_ready(const pico_audio_pdm_t *pdm);

/** Mute: output a zero-level bitstream (keeps the idle pattern running). */
void pico_audio_pdm_set_mute(pico_audio_pdm_t *pdm, bool mute);

/** Linear gain in Q16: 0 = silence, 65535 = unity (default). */
void pico_audio_pdm_set_volume(pico_audio_pdm_t *pdm, uint16_t volume_q16);

/** Double the sample before modulation, clamped to int16 (for TX drive). */
void pico_audio_pdm_set_tx_boost(pico_audio_pdm_t *pdm, bool boost);

#ifdef __cplusplus
}
#endif

#endif /* PICO_AUDIO_PDM_H_ */
