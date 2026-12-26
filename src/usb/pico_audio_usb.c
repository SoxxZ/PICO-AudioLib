/*
 * PICOAudioLib - USB Audio Class 2 (UAC2) mono headset bridge for TinyUSB
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <string.h>

#include "tusb.h"
#include "pico_audio_usb.h"

/* Feature unit state. Index 0 is the master channel, 1 the (single) logical
 * channel; UAC2 allows bChannelNumber 0..N for a unit with N logical channels. */
#define PICO_AUDIO_USB_MAX_CHANNELS 2u

static pico_audio_usb_config_t cfg;
static bool initialized;

static uint8_t mute[PICO_AUDIO_USB_MAX_CHANNELS];
static int16_t volume_db_q8[PICO_AUDIO_USB_MAX_CHANNELS];
static uint16_t volume_q16 = 65535;

static bool spk_streaming;
static bool mic_streaming;
static int16_t last_sample;

static uint16_t linear_gain_q16(int16_t db_q8)
{
    /* UAC2 volume is in 1/256 dB; 0 = 0 dB, -12800 = -50 dB. */
    float gain = powf(10.0f, ((float)db_q8 / 256.0f) / 20.0f);
    int32_t q = (int32_t)(gain * 65535.0f + 0.5f);
    if (q > 65535) {
        q = 65535;
    }
    if (q < 0) {
        q = 0;
    }
    return (uint16_t)q;
}

void pico_audio_usb_init(const pico_audio_usb_config_t *config)
{
    if (config == NULL) {
        return;
    }
    cfg = *config;
    memset(mute, 0, sizeof(mute));
    memset(volume_db_q8, 0, sizeof(volume_db_q8));
    volume_q16 = 65535;
    spk_streaming = false;
    mic_streaming = false;
    last_sample = 0;
    initialized = true;
}

/* ---------------------------------------------------------------------- */
/* UAC2 control requests (clock source + speaker feature unit)            */
/* ---------------------------------------------------------------------- */

static bool clock_get_request(uint8_t rhport, audio_control_request_t const *request)
{
    if (request->bEntityID != PICO_AUDIO_USB_ENTITY_CLOCK) {
        return false;
    }

    if (request->bControlSelector == AUDIO_CS_CTRL_SAM_FREQ) {
        if (request->bRequest == AUDIO_CS_REQ_CUR) {
            audio_control_cur_4_t curf = { .bCur = (int32_t)tu_htole32(PICO_AUDIO_USB_SAMPLE_RATE) };
            return tud_audio_buffer_and_schedule_control_xfer(rhport,
                (tusb_control_request_t const *)request, &curf, sizeof(curf));
        } else if (request->bRequest == AUDIO_CS_REQ_RANGE) {
            audio_control_range_4_n_t(1) rangef = {
                .wNumSubRanges = tu_htole16(1),
                .subrange[0] = {
                    .bMin = (int32_t)tu_htole32(PICO_AUDIO_USB_SAMPLE_RATE),
                    .bMax = (int32_t)tu_htole32(PICO_AUDIO_USB_SAMPLE_RATE),
                    .bRes = 0,
                },
            };
            return tud_audio_buffer_and_schedule_control_xfer(rhport,
                (tusb_control_request_t const *)request, &rangef, sizeof(rangef));
        }
    } else if (request->bControlSelector == AUDIO_CS_CTRL_CLK_VALID &&
               request->bRequest == AUDIO_CS_REQ_CUR) {
        audio_control_cur_1_t cur_valid = { .bCur = 1 };
        return tud_audio_buffer_and_schedule_control_xfer(rhport,
            (tusb_control_request_t const *)request, &cur_valid, sizeof(cur_valid));
    }
    return false;
}

static bool clock_set_request(audio_control_request_t const *request, uint8_t const *buf)
{
    if (request->bEntityID != PICO_AUDIO_USB_ENTITY_CLOCK) {
        return false;
    }
    if (request->bControlSelector == AUDIO_CS_CTRL_SAM_FREQ &&
        request->bRequest == AUDIO_CS_REQ_CUR) {
        uint32_t rate = (uint32_t)((audio_control_cur_4_t const *)buf)->bCur;
        /* Only 48 kHz is supported; stall any other request. */
        return rate == PICO_AUDIO_USB_SAMPLE_RATE;
    }
    return false;
}

static bool feature_unit_get_request(uint8_t rhport, audio_control_request_t const *request)
{
    if (request->bEntityID != PICO_AUDIO_USB_ENTITY_SPK_FEATURE_UNIT) {
        return false;
    }
    uint8_t ch = request->bChannelNumber;

    if (request->bControlSelector == AUDIO_FU_CTRL_MUTE && request->bRequest == AUDIO_CS_REQ_CUR) {
        audio_control_cur_1_t mute1 = { .bCur = (ch < PICO_AUDIO_USB_MAX_CHANNELS) ? mute[ch] : 0 };
        return tud_audio_buffer_and_schedule_control_xfer(rhport,
            (tusb_control_request_t const *)request, &mute1, sizeof(mute1));
    } else if (request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
        if (request->bRequest == AUDIO_CS_REQ_CUR) {
            int16_t vol = (ch < PICO_AUDIO_USB_MAX_CHANNELS) ? volume_db_q8[ch] : 0;
            audio_control_cur_2_t cur_vol = { .bCur = (int16_t)tu_htole16((uint16_t)vol) };
            return tud_audio_buffer_and_schedule_control_xfer(rhport,
                (tusb_control_request_t const *)request, &cur_vol, sizeof(cur_vol));
        } else if (request->bRequest == AUDIO_CS_REQ_RANGE) {
            audio_control_range_2_n_t(1) range_vol = {
                .wNumSubRanges = tu_htole16(1),
                .subrange[0] = {
                    .bMin = (int16_t)tu_htole16((uint16_t)-12800), /* -50 dB */
                    .bMax = (int16_t)tu_htole16((uint16_t)0),      /*   0 dB */
                    .bRes = tu_htole16(256),                       /*   1 dB */
                },
            };
            return tud_audio_buffer_and_schedule_control_xfer(rhport,
                (tusb_control_request_t const *)request, &range_vol, sizeof(range_vol));
        }
    }
    return false;
}

static bool feature_unit_set_request(audio_control_request_t const *request, uint8_t const *buf)
{
    if (request->bEntityID != PICO_AUDIO_USB_ENTITY_SPK_FEATURE_UNIT) {
        return false;
    }
    if (request->bRequest != AUDIO_CS_REQ_CUR) {
        return false;
    }
    uint8_t ch = request->bChannelNumber;

    if (request->bControlSelector == AUDIO_FU_CTRL_MUTE) {
        if (ch >= PICO_AUDIO_USB_MAX_CHANNELS) {
            return false;
        }
        mute[ch] = ((audio_control_cur_1_t const *)buf)->bCur ? 1 : 0;
        return true;
    } else if (request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
        if (ch >= PICO_AUDIO_USB_MAX_CHANNELS) {
            return false;
        }
        volume_db_q8[ch] = (int16_t)tu_le16toh((uint16_t)((audio_control_cur_2_t const *)buf)->bCur);
        if (ch == 0) {
            volume_q16 = linear_gain_q16(volume_db_q8[0]);
        }
        return true;
    }
    return false;
}

/* ---------------------------------------------------------------------- */
/* TinyUSB audio callbacks (weak in TinyUSB, owned here by the library)    */
/* ---------------------------------------------------------------------- */

bool tud_audio_get_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    audio_control_request_t const *request = (audio_control_request_t const *)p_request;

    if (request->bEntityID == PICO_AUDIO_USB_ENTITY_CLOCK) {
        return clock_get_request(rhport, request);
    }
    if (request->bEntityID == PICO_AUDIO_USB_ENTITY_SPK_FEATURE_UNIT) {
        return feature_unit_get_request(rhport, request);
    }
    return false;
}

bool tud_audio_set_req_entity_cb(uint8_t rhport, tusb_control_request_t const *p_request, uint8_t *buf)
{
    (void)rhport;
    audio_control_request_t const *request = (audio_control_request_t const *)p_request;

    if (request->bEntityID == PICO_AUDIO_USB_ENTITY_SPK_FEATURE_UNIT) {
        return feature_unit_set_request(request, buf);
    }
    if (request->bEntityID == PICO_AUDIO_USB_ENTITY_CLOCK) {
        return clock_set_request(request, buf);
    }
    return false;
}

static void update_stream_state(uint8_t itf, bool active)
{
    if (!initialized) {
        return;
    }
    if (itf == cfg.itf_speaker && itf != cfg.itf_microphone) {
        spk_streaming = active;
    } else if (itf == cfg.itf_microphone && itf != cfg.itf_speaker) {
        mic_streaming = active;
    } else {
        return;
    }
    if (cfg.on_stream_state != NULL) {
        cfg.on_stream_state(spk_streaming, mic_streaming, cfg.ctx);
    }
}

bool tud_audio_set_itf_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    (void)rhport;
    uint8_t const itf = (uint8_t)tu_le16toh(p_request->wIndex);
    uint8_t const alt = (uint8_t)tu_le16toh(p_request->wValue);

    update_stream_state(itf, alt != 0);
    return true;
}

bool tud_audio_set_itf_close_EP_cb(uint8_t rhport, tusb_control_request_t const *p_request)
{
    (void)rhport;
    uint8_t const itf = (uint8_t)tu_le16toh(p_request->wIndex);

    update_stream_state(itf, false);
    return true;
}

bool tud_audio_tx_done_pre_load_cb(uint8_t rhport, uint8_t func_id,
                                   uint8_t ep_in, uint8_t cur_alt_setting)
{
    (void)rhport;
    (void)func_id;
    (void)ep_in;
    (void)cur_alt_setting;
    return true;
}

/* ---------------------------------------------------------------------- */
/* Audio task                                                              */
/* ---------------------------------------------------------------------- */

void pico_audio_usb_task(void)
{
    int16_t buf[48];
    uint16_t n;

    /* Drain everything the host has sent since the last call (may be more
     * than one packet after main-loop jitter). Reading here instead of in
     * rx_done_pre_read_cb means no packet is overwritten unread, which was
     * dropping samples and showing up as phase glitches. An odd-length tail
     * byte is consumed too (the next sample simply starts at the next byte). */
    while ((n = tud_audio_read(buf, sizeof(buf))) > 0) {
        int count = n / 2;
        for (int i = 0; i < count; i++) {
            last_sample = buf[i];
            if (cfg.on_tx_sample != NULL) {
                cfg.on_tx_sample(buf[i], cfg.ctx);
            }
        }
    }

    /* Keep the sink fed between USB packets. Repeat the last REAL sample
     * instead of zero: a clock-skew slip becomes a single-sample phase step
     * (0.13 rad at 997 Hz, below the 0.35 rad detector) rather than a
     * full-amplitude zero hole that distorts the waveform. */
    if (cfg.on_tx_sample != NULL && cfg.tx_ready != NULL) {
        while (cfg.tx_ready(cfg.ctx)) {
            cfg.on_tx_sample(last_sample, cfg.ctx);
        }
    }
}

bool pico_audio_usb_speaker_streaming(void)
{
    return spk_streaming;
}

bool pico_audio_usb_mic_streaming(void)
{
    return mic_streaming;
}

bool pico_audio_usb_muted(void)
{
    return mute[0] != 0;
}

uint16_t pico_audio_usb_volume_q16(void)
{
    return mute[0] ? 0 : volume_q16;
}

int16_t pico_audio_usb_volume_db_q8(void)
{
    return volume_db_q8[0];
}
