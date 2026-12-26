/*
 * pdm_tone - PDM output without USB
 *
 * Emits a 1 kHz sine through the PDM driver on GPIO 17. Connect a simple RC
 * low-pass (e.g. 1 kOhm + 10 nF) after the pin to recover an analog signal.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>

#include "pico/stdlib.h"
#include "pico_audio_pdm.h"

#define PDM_PIN 17
#define TONE_HZ 1000
#define SINE_SAMPLES (PICO_AUDIO_SAMPLE_RATE / TONE_HZ) /* 48 samples = one period */

int main(void)
{
    static pico_audio_pdm_t pdm;

    stdio_init_all();

    if (!pico_audio_pdm_init(&pdm, &(pico_audio_pdm_config_t){
            .pio = pio1,
            .sm = PICO_AUDIO_PDM_SM_AUTO,
            .pin = PDM_PIN,
        })) {
        for (;;) {
            /* no free PIO state machine */
        }
    }

    static int16_t sine[SINE_SAMPLES];
    for (int i = 0; i < SINE_SAMPLES; i++) {
        sine[i] = (int16_t)(sinf(2.0f * (float)M_PI * (float)i / (float)SINE_SAMPLES) * 16384.0f);
    }

    for (;;) {
        for (int i = 0; i < SINE_SAMPLES; i++) {
            /* Blocking write: the PIO drains the FIFO at 48 kHz, which paces the loop */
            pico_audio_pdm_write(&pdm, sine[i]);
        }
    }
}
