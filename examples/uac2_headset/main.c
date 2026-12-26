/*
 * uac2_headset - UAC2 microphone + speaker with PDM output (no application
 * logic: no PTT, no CDC, no board LED).
 *
 *   ADC GPIO 26 -> USB microphone (48 kHz, 16-bit mono)
 *   USB speaker (48 kHz, 16-bit mono) -> PDM GPIO 17
 *
 * The host mute and volume controls of the UAC2 feature unit are applied to
 * the PDM output.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "pico/stdlib.h"
#include "bsp/board_api.h"
#include "tusb.h"

#include "pico_audio_adc.h"
#include "pico_audio_adc_correction.h"
#include "pico_audio_pdm.h"
#include "pico_audio_usb.h"
#include "usb_descriptors.h"

#define ADC_PIN 26
#define PDM_PIN 17

static pico_audio_adc_t adc;
static pico_audio_pdm_t pdm;

/* Microphone path: runs in the ADC DMA interrupt, hands the block to TinyUSB. */
static void mic_on_block(int16_t *samples, size_t count, void *ctx)
{
    (void)ctx;
    tud_audio_write(samples, (uint16_t)(count * sizeof(int16_t)));
}

/* Speaker path: called from pico_audio_usb_task() in the main loop. */
static void spk_on_sample(int16_t sample, void *ctx)
{
    (void)ctx;
    pico_audio_pdm_write(&pdm, sample);
}

static bool spk_tx_ready(void *ctx)
{
    (void)ctx;
    return pico_audio_pdm_is_ready(&pdm);
}

int main(void)
{
    board_init();

    if (!pico_audio_pdm_init(&pdm, &(pico_audio_pdm_config_t){
            .pio = pio1,
            .sm = PICO_AUDIO_PDM_SM_AUTO,
            .pin = PDM_PIN,
        })) {
        for (;;) {
            /* no free PIO state machine */
        }
    }

    pico_audio_adc_config_t adc_cfg = PICO_AUDIO_ADC_CONFIG_DEFAULT(
        ADC_PIN, PICO_AUDIO_ADC_OVERSAMPLE_DEFAULT, PICO_AUDIO_ADC_BIAS_DEFAULT, mic_on_block, NULL);
    adc_cfg.correction_lut = pico_audio_adc_diginterface_lut();
    if (!pico_audio_adc_init(&adc, &adc_cfg)) {
        for (;;) {
            /* ADC setup failed */
        }
    }

    pico_audio_usb_init(&(pico_audio_usb_config_t){
        .itf_speaker = ITF_NUM_AUDIO_STREAMING_SPK,
        .itf_microphone = ITF_NUM_AUDIO_STREAMING_MIC,
        .on_tx_sample = spk_on_sample,
        .tx_ready = spk_tx_ready,
        .on_stream_state = NULL,
        .ctx = NULL,
    });

    tusb_init();

    uint16_t applied_gain = PICO_AUDIO_PDM_VOLUME_MAX;
    for (;;) {
        tud_task();
        pico_audio_usb_task();

        uint16_t gain = pico_audio_usb_volume_q16();
        if (gain != applied_gain) {
            applied_gain = gain;
            pico_audio_pdm_set_volume(&pdm, gain);
        }
    }
}
