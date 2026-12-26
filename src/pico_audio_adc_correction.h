/*
 * PICOAudioLib - optional per-code correction table for the RP2040 ADC
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef PICO_AUDIO_ADC_CORRECTION_H_
#define PICO_AUDIO_ADC_CORRECTION_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Number of entries in a correction LUT (one per 12-bit code). */
#define PICO_AUDIO_ADC_LUT_SIZE 4096u

/**
 * Build a 4096-entry correction LUT: lut[i] = correct(i).
 * The LUT must live as long as the ADC is capturing (8 KB).
 */
void pico_audio_adc_build_lut(uint16_t *lut, uint16_t (*correct)(uint16_t raw));

/**
 * Measured per-code DNL correction for the PICO-Diginterface ADC front-end
 * (calibration battery of 2026-10-22). Compensates the code-boundary
 * non-linearity of the RP2040 SAR ADC; note this is a property of the chip's
 * ADC, not of the PICO-Diginterface board itself, so it is a good starting
 * point for any RP2040 design.
 */
uint16_t pico_audio_adc_diginterface_correct(uint16_t raw);

/**
 * Pointer to a lazily built LUT filled with pico_audio_adc_diginterface_correct().
 * 8 KB of .bss, only linked in when this function is referenced. Not
 * thread-safe: call it once from main before starting the ADC.
 *
 * Typical use:
 *   cfg.correction_lut = pico_audio_adc_diginterface_lut();
 *   pico_audio_adc_init(&adc, &cfg);
 */
const uint16_t *pico_audio_adc_diginterface_lut(void);

#ifdef __cplusplus
}
#endif

#endif /* PICO_AUDIO_ADC_CORRECTION_H_ */
