/*
 * PICOAudioLib - ADC capture for the RP2040
 *
 * 48 kHz 16-bit mono capture from the RP2040's 12-bit SAR ADC, using
 * oversampling and ping-pong DMA. The driver knows nothing about USB: each
 * finished block is handed to the on_block callback (run in interrupt
 * context) so the application can send it wherever it wants.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef PICO_AUDIO_ADC_H_
#define PICO_AUDIO_ADC_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Sample rate of the ADC output and of the whole library. */
#define PICO_AUDIO_ADC_SAMPLE_RATE 48000u

/**
 * Output samples per DMA buffer (default 48 = 1 ms at 48 kHz).
 * Each finished block invokes the on_block callback once.
 */
#ifndef PICO_AUDIO_ADC_BLOCK_SAMPLES
#define PICO_AUDIO_ADC_BLOCK_SAMPLES 48u
#endif

/** Highest supported oversampling factor (compile-time RAM budget). */
#ifndef PICO_AUDIO_ADC_MAX_OVERSAMPLE
#define PICO_AUDIO_ADC_MAX_OVERSAMPLE 16u
#endif

/** ADC clock divider: ADC_SAMPLE_RATE * oversample. */
#define PICO_AUDIO_ADC_OVERSAMPLE_DEFAULT 8u
/** Mid-scale of the 12-bit ADC when no calibration is given. */
#define PICO_AUDIO_ADC_BIAS_DEFAULT 2048u

/** Called from the DMA interrupt with one block of converted samples. */
typedef void (*pico_audio_adc_block_cb_t)(int16_t *samples, size_t count, void *ctx);

/** Configuration passed to pico_audio_adc_init(). */
typedef struct {
    uint8_t pin;                  /**< GPIO 26..29 (ADC0..ADC3) */
    uint8_t oversample;           /**< 1..PICO_AUDIO_ADC_MAX_OVERSAMPLE */
    uint16_t bias;                /**< measured mid-scale code (2048 = uncalibrated) */
    const uint16_t *correction_lut; /**< optional 4096-entry per-code LUT, NULL = raw */
    pico_audio_adc_block_cb_t on_block; /**< block callback (interrupt context), may be NULL */
    void *ctx;                    /**< opaque pointer passed to on_block */
} pico_audio_adc_config_t;

/** Initialise the fields every board needs; set correction_lut afterwards if wanted. */
#define PICO_AUDIO_ADC_CONFIG_DEFAULT(pin_, oversample_, bias_, on_block_, ctx_) \
    {                                                                            \
        .pin = (pin_),                                                           \
        .oversample = (oversample_),                                             \
        .bias = (bias_),                                                         \
        .correction_lut = NULL,                                                  \
        .on_block = (on_block_),                                                 \
        .ctx = (ctx_),                                                           \
    }

/** Driver state. Only one instance is supported: the RP2040 has one ADC. */
typedef struct pico_audio_adc {
    bool active;
    uint8_t pin;
    uint8_t channel;
    uint8_t oversample;
    uint16_t bias;
    const uint16_t *lut;
    pico_audio_adc_block_cb_t on_block;
    void *ctx;
    int dma_chan_a;
    int dma_chan_b;
    uint16_t buf_a[PICO_AUDIO_ADC_BLOCK_SAMPLES * PICO_AUDIO_ADC_MAX_OVERSAMPLE];
    uint16_t buf_b[PICO_AUDIO_ADC_BLOCK_SAMPLES * PICO_AUDIO_ADC_MAX_OVERSAMPLE];
    int16_t block[PICO_AUDIO_ADC_BLOCK_SAMPLES];
} pico_audio_adc_t;

/**
 * Start continuous capture.
 *
 * Claims the ADC, two DMA channels and DMA_IRQ_0 (exclusive handler). The
 * first call configures the ADC clock for PICO_AUDIO_ADC_SAMPLE_RATE *
 * oversample. Returns false if an instance is already running or if config
 * is invalid (pin not 26..29, oversample 0 or > PICO_AUDIO_ADC_MAX_OVERSAMPLE).
 */
bool pico_audio_adc_init(pico_audio_adc_t *adc, const pico_audio_adc_config_t *config);

/** Stop capture and release the DMA channels, IRQ and ADC. */
void pico_audio_adc_deinit(pico_audio_adc_t *adc);

#ifdef __cplusplus
}
#endif

#endif /* PICO_AUDIO_ADC_H_ */
