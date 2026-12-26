/*
 * PICOAudioLib - ADC capture for the RP2040
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "pico_audio_adc.h"
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/irq.h"

static pico_audio_adc_t *adc_instance;

/* Average -> bias -> scale to int16, clamped. (avg - bias) * 16 overflows
 * int16 near the ADC rails, so the arithmetic is done in int. */
static inline int16_t adc_emit(const pico_audio_adc_t *adc, uint32_t sum)
{
    uint32_t avg = sum / adc->oversample;
    int v = ((int)avg - (int)adc->bias) * 16;
    if (v > 32767) {
        v = 32767;
    }
    if (v < -32768) {
        v = -32768;
    }
    return (int16_t)v;
}

/*
 * Convert one raw DMA buffer into adc->block and pass it to the callback.
 * The LUT (if any) is applied to every RAW code before averaging: averaging
 * first hides code-boundary non-linearity, which is the measured distortion.
 * Raw codes are masked to 12 bits because RP2040-E11 says the ERR/VSRC bits
 * can be set in the upper bits of the FIFO word.
 */
static void adc_process_block(pico_audio_adc_t *adc, const uint16_t *raw)
{
    const uint16_t *lut = adc->lut;
    unsigned int os = adc->oversample;
    int o = 0;

    for (unsigned int i = 0; i < PICO_AUDIO_ADC_BLOCK_SAMPLES; i++) {
        uint32_t sum = 0;
        const uint16_t *p = raw + i * os;
        for (unsigned int j = 0; j < os; j++) {
            uint16_t code = p[j] & 0xFFFu;
            sum += lut != NULL ? lut[code] : code;
        }
        adc->block[o++] = adc_emit(adc, sum);
    }

    if (adc->on_block != NULL) {
        adc->on_block(adc->block, PICO_AUDIO_ADC_BLOCK_SAMPLES, adc->ctx);
    }
}

static void adc_dma_irq(void)
{
    pico_audio_adc_t *adc = adc_instance;
    if (adc == NULL) {
        return;
    }

    const uint32_t mask_a = 1u << adc->dma_chan_a;
    const uint32_t mask_b = 1u << adc->dma_chan_b;
    const uint32_t flags = dma_hw->ints0;

    if (flags & mask_a) {
        dma_hw->ints0 = mask_a;
        /* re-arm before the chained channel finishes: reset the address and
         * the transfer count of the buffer that is no longer being filled */
        dma_channel_set_write_addr(adc->dma_chan_a, adc->buf_a, false);
        dma_channel_set_trans_count(adc->dma_chan_a, PICO_AUDIO_ADC_BLOCK_SAMPLES * adc->oversample, false);
        adc_process_block(adc, adc->buf_a);
    }
    if (flags & mask_b) {
        dma_hw->ints0 = mask_b;
        dma_channel_set_write_addr(adc->dma_chan_b, adc->buf_b, false);
        dma_channel_set_trans_count(adc->dma_chan_b, PICO_AUDIO_ADC_BLOCK_SAMPLES * adc->oversample, false);
        adc_process_block(adc, adc->buf_b);
    }
}

bool pico_audio_adc_init(pico_audio_adc_t *adc, const pico_audio_adc_config_t *config)
{
    if (adc == NULL || config == NULL || adc_instance != NULL || adc->active) {
        return false;
    }
    if (config->pin < 26 || config->pin > 29) {
        return false;
    }
    if (config->oversample == 0 || config->oversample > PICO_AUDIO_ADC_MAX_OVERSAMPLE) {
        return false;
    }

    adc->pin = config->pin;
    adc->channel = (uint8_t)(config->pin - 26);
    adc->oversample = config->oversample;
    adc->bias = config->bias;
    adc->lut = config->correction_lut;
    adc->on_block = config->on_block;
    adc->ctx = config->ctx;

    adc_init();
    sleep_us(10);
    adc_gpio_init(adc->pin);
    adc_select_input(adc->channel);
    adc_fifo_setup(true, true, 1, false, false);

    /* ADC clock = clk_adc / (div + 1); div is fractional. */
    float div = (float)clock_get_hz(clk_adc) /
                    (float)(PICO_AUDIO_ADC_SAMPLE_RATE * (uint32_t)adc->oversample) - 1.0f;
    adc_set_clkdiv(div);

    int chan_a = dma_claim_unused_channel(false);
    int chan_b = dma_claim_unused_channel(false);
    if (chan_a < 0 || chan_b < 0) {
        if (chan_a >= 0) {
            dma_channel_unclaim(chan_a);
        }
        if (chan_b >= 0) {
            dma_channel_unclaim(chan_b);
        }
        return false;
    }
    adc->dma_chan_a = chan_a;
    adc->dma_chan_b = chan_b;

    const uint transfer_count = PICO_AUDIO_ADC_BLOCK_SAMPLES * adc->oversample;

    dma_channel_config dc_a = dma_channel_get_default_config(adc->dma_chan_a);
    channel_config_set_transfer_data_size(&dc_a, DMA_SIZE_16);
    channel_config_set_read_increment(&dc_a, false);
    channel_config_set_write_increment(&dc_a, true);
    channel_config_set_dreq(&dc_a, DREQ_ADC);
    channel_config_set_chain_to(&dc_a, adc->dma_chan_b);
    dma_channel_configure(adc->dma_chan_a, &dc_a, adc->buf_a, &adc_hw->fifo, transfer_count, false);

    dma_channel_config dc_b = dma_channel_get_default_config(adc->dma_chan_b);
    channel_config_set_transfer_data_size(&dc_b, DMA_SIZE_16);
    channel_config_set_read_increment(&dc_b, false);
    channel_config_set_write_increment(&dc_b, true);
    channel_config_set_dreq(&dc_b, DREQ_ADC);
    channel_config_set_chain_to(&dc_b, adc->dma_chan_a);
    dma_channel_configure(adc->dma_chan_b, &dc_b, adc->buf_b, &adc_hw->fifo, transfer_count, false);

    adc_instance = adc;
    adc->active = true;

    dma_channel_set_irq0_enabled(adc->dma_chan_a, true);
    dma_channel_set_irq0_enabled(adc->dma_chan_b, true);
    irq_set_exclusive_handler(DMA_IRQ_0, adc_dma_irq);
    irq_set_enabled(DMA_IRQ_0, true);

    adc_run(true);
    dma_channel_start(adc->dma_chan_a);
    return true;
}

void pico_audio_adc_deinit(pico_audio_adc_t *adc)
{
    if (adc == NULL || !adc->active) {
        return;
    }

    dma_channel_set_irq0_enabled(adc->dma_chan_a, false);
    dma_channel_set_irq0_enabled(adc->dma_chan_b, false);
    irq_set_enabled(DMA_IRQ_0, false);
    irq_remove_handler(DMA_IRQ_0, adc_dma_irq);
    adc_run(false);
    adc_fifo_drain();

    dma_channel_abort(adc->dma_chan_a);
    dma_channel_abort(adc->dma_chan_b);
    dma_channel_unclaim(adc->dma_chan_a);
    dma_channel_unclaim(adc->dma_chan_b);

    adc_instance = NULL;
    adc->active = false;
}
