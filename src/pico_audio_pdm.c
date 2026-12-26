/*
 * PICOAudioLib - PDM audio output for the RP2040
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "pico_audio_pdm.h"
#include "pico_audio_pdm.pio.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"

static uint32_t sdm_process(pico_audio_pdm_t *pdm, int16_t sig)
{
    uint32_t out = 0;
    int32_t d = -32767 - sig;
    for (int j = 0; j < (int)PICO_AUDIO_PDM_OSR; j++) {
        int32_t etmp = d + 2 * pdm->sdm[0] - pdm->sdm[1];
        pdm->sdm[1] = pdm->sdm[0];
        pdm->sdm[0] = etmp;
        if (etmp < 0) {
            pdm->sdm[0] += 65534;
            out |= (1u << j);
        }
    }
    return out;
}

static int16_t apply_gain(const pico_audio_pdm_t *pdm, int16_t sample)
{
    if (pdm->muted) {
        sample = 0;
    }
    sample = (int16_t)(((int32_t)sample * pdm->volume) >> 16);
    if (pdm->tx_boost) {
        int32_t boosted = (int32_t)sample * 2;
        if (boosted > 32767) {
            boosted = 32767;
        }
        if (boosted < -32768) {
            boosted = -32768;
        }
        sample = (int16_t)boosted;
    }
    return sample;
}

bool pico_audio_pdm_init(pico_audio_pdm_t *pdm, const pico_audio_pdm_config_t *config)
{
    if (pdm == NULL || config == NULL) {
        return false;
    }

    pdm->pio = config->pio;
    pdm->pin = config->pin;
    pdm->enabled = false;

    if (config->sm == PICO_AUDIO_PDM_SM_AUTO) {
        int sm = pio_claim_unused_sm(pdm->pio, false);
        if (sm < 0) {
            return false;
        }
        pdm->sm = (uint)sm;
    } else if (config->sm < 4u) {
        if (!pio_sm_is_claimed(pdm->pio, config->sm)) {
            pio_sm_claim(pdm->pio, config->sm);
        }
        pdm->sm = config->sm;
    } else {
        return false;
    }

    int offset = pio_add_program(pdm->pio, &pico_audio_pdm_program);
    if (offset < 0) {
        pio_sm_unclaim(pdm->pio, pdm->sm);
        return false;
    }
    pdm->program_offset = (uint)offset;

    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, pdm->program_offset, pdm->program_offset);
    sm_config_set_out_pins(&c, pdm->pin, 1);
    sm_config_set_out_shift(&c, true, true, 32);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (float)PICO_AUDIO_PDM_BITRATE);

    pio_gpio_init(pdm->pio, pdm->pin);
    pio_sm_set_consecutive_pindirs(pdm->pio, pdm->sm, pdm->pin, 1, true);
    pio_sm_init(pdm->pio, pdm->sm, pdm->program_offset, &c);

    pdm->sdm[0] = 0;
    pdm->sdm[1] = 0;
    pdm->muted = false;
    pdm->tx_boost = false;
    pdm->volume = PICO_AUDIO_PDM_VOLUME_MAX;

    pio_sm_set_enabled(pdm->pio, pdm->sm, true);
    pdm->enabled = true;
    return true;
}

void pico_audio_pdm_deinit(pico_audio_pdm_t *pdm)
{
    if (pdm == NULL || !pdm->enabled) {
        return;
    }
    pio_sm_set_enabled(pdm->pio, pdm->sm, false);
    pio_sm_unclaim(pdm->pio, pdm->sm);
    pio_remove_program(pdm->pio, &pico_audio_pdm_program, pdm->program_offset);
    gpio_init(pdm->pin);
    gpio_set_dir(pdm->pin, GPIO_IN);
    pdm->enabled = false;
}

void pico_audio_pdm_write(pico_audio_pdm_t *pdm, int16_t sample)
{
    if (pdm == NULL || !pdm->enabled) {
        return;
    }
    uint32_t word = sdm_process(pdm, apply_gain(pdm, sample));
    while (pio_sm_is_tx_fifo_full(pdm->pio, pdm->sm)) {
        /* wait for the PIO to drain a word (FIFO is 8 deep when joined TX) */
    }
    pdm->pio->txf[pdm->sm] = word;
}

bool pico_audio_pdm_try_write(pico_audio_pdm_t *pdm, int16_t sample)
{
    if (pdm == NULL || !pdm->enabled || pio_sm_is_tx_fifo_full(pdm->pio, pdm->sm)) {
        return false;
    }
    pdm->pio->txf[pdm->sm] = sdm_process(pdm, apply_gain(pdm, sample));
    return true;
}

bool pico_audio_pdm_is_ready(const pico_audio_pdm_t *pdm)
{
    if (pdm == NULL || !pdm->enabled) {
        return false;
    }
    return !pio_sm_is_tx_fifo_full(pdm->pio, pdm->sm);
}

void pico_audio_pdm_set_mute(pico_audio_pdm_t *pdm, bool mute)
{
    if (pdm != NULL) {
        pdm->muted = mute;
    }
}

void pico_audio_pdm_set_volume(pico_audio_pdm_t *pdm, uint16_t volume_q16)
{
    if (pdm != NULL) {
        pdm->volume = volume_q16;
    }
}

void pico_audio_pdm_set_tx_boost(pico_audio_pdm_t *pdm, bool boost)
{
    if (pdm != NULL) {
        pdm->tx_boost = boost;
    }
}
