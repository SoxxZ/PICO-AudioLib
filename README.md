# PICOAudioLib

![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue)
![Build](https://github.com/SoxxZ/PICO-AudioLib/actions/workflows/build.yml/badge.svg)

A small audio library for the RP2040 / Raspberry Pi Pico: **48 kHz, 16-bit, mono**
capture and playback with as little application coupling as possible.

It was extracted from the audio framework of [PICO-Diginterface](https://github.com/SoxxZ/PICO-Diginterface),
a USB digital interface for amateur radio. The library keeps the audio parts and
leaves PTT, CAT/CDC, LEDs and board-specific logic where they belong: in the
application.

```
            +-------------------------------------------------------+
            |                    your application                   |
            +-------------------------------------------------------+
               |                     |                      |
        pico_audio_pdm       pico_audio_adc        pico_audio_usb (optional)
      PDM output (PIO)    ADC capture (DMA)     UAC2 bridge (TinyUSB)
               |                     |                      |
         GPIO -> RC ->       GPIO 26..29 analog      USB host: mic + speaker
         radio audio in             in
```

## Features

- **`pico_audio_pdm`** - 2nd-order sigma-delta modulator at 32 PDM bits per sample
  (1.536 MHz bitstream), shifted out by a one-instruction PIO program. Per-instance
  state, configurable PIO / state machine / GPIO, mute, Q16 volume and TX boost.
- **`pico_audio_adc`** - RP2040 12-bit ADC capture with oversampling (default 8x)
  and ping-pong DMA. Applies an optional per-code correction LUT and bias, then
  delivers 48-sample blocks to a callback. No knowledge of USB.
- **`pico_audio_usb`** - optional UAC2 mono headset bridge built on TinyUSB:
  clock source, mute/volume feature unit, streaming state tracking, speaker
  drain/underrun policy and a ready-made descriptor macro. The application
  keeps ownership of its USB descriptors.
- **`pico_audio_adc_correction`** - helper to build per-code LUTs and the measured
  DNL correction table from the PICO-Diginterface ADC characterization.
- **TinyUSB patch** - bundled and applied automatically (optional) for the
  RP2040 DPRAM allocator bug that hangs UAC2 `SET_INTERFACE` on TinyUSB 0.18.0.

Everything is **48 kHz mono** by design. See [Limitations](#limitations).

## Repository layout

```
PICOAudioLib/
├── src/
│   ├── pico_audio_pdm.{c,h} + pico_audio_pdm.pio   target pico_audio
│   ├── pico_audio_adc.{c,h}                        target pico_audio
│   ├── pico_audio_adc_correction.{c,h}             target pico_audio
│   └── usb/pico_audio_usb.{c,h}                    target pico_audio_usb
├── patches/                                        TinyUSB RP2040 driver patches
├── examples/
│   ├── pdm_tone/          PDM sine, no USB
│   └── uac2_headset/      UAC2 microphone + speaker with PDM output
├── cmake/pico_sdk_import.cmake
├── CMakeLists.txt
└── LICENSE
```

## Requirements

- Raspberry Pi Pico SDK (CI builds against **2.3.1**, developed against 2.2.0)
- CMake 3.19+
- ARM GCC toolchain (`arm-none-eabi-gcc`)
- For `pico_audio_usb`: the SDK's bundled TinyUSB and a `tusb_config.h` from your application

## Getting started

### As a library in your project

Copy or add this repository as a submodule and add it after `pico_sdk_init()`:

```cmake
# CMakeLists.txt of your application
include(pico_sdk_import.cmake)
project(my_app C CXX ASM)
pico_sdk_init()

set(PICOAUDIOLIB_BUILD_EXAMPLES OFF)
set(PICOAUDIOLIB_BUILD_USB ON)          # OFF if you only need PDM / ADC
add_subdirectory(PICOAudioLib)          # or FetchContent
```

The library defines two targets:

| Target | Contents | Depends on |
| --- | --- | --- |
| `pico_audio` | PDM output, ADC capture, correction helpers | `pico_stdlib`, `hardware_adc`, `hardware_dma`, `hardware_pio` |
| `pico_audio_usb` | UAC2 bridge + callbacks, descriptor macro | `pico_audio`, `tinyusb_device`, `m` |

Library options (set before `add_subdirectory`):

| Option | Default | Meaning |
| --- | --- | --- |
| `PICOAUDIOLIB_BUILD_EXAMPLES` | `ON` when standalone, `OFF` otherwise | Build the example programs |
| `PICOAUDIOLIB_BUILD_USB` | `ON` | Build `pico_audio_usb` |
| `PICOAUDIOLIB_PATCH_TINYUSB` | `ON` | Copy `patches/` over the SDK's TinyUSB RP2040 port at configure time |

If you use `pico_audio_usb`, your application must provide `tusb_config.h`.
`pico_audio_usb.c` includes `tusb.h`, which pulls it in, so make the directory
with your `tusb_config.h` visible to the library target, either before adding
the library:

```cmake
set(PICOAUDIOLIB_TUSB_CONFIG_DIR ${CMAKE_CURRENT_LIST_DIR})
add_subdirectory(PICOAudioLib)
```

or afterwards:

```cmake
target_include_directories(pico_audio_usb PRIVATE ${CMAKE_CURRENT_LIST_DIR})
```

`examples/uac2_headset/tusb_config.h` is a complete working reference for the
UAC2 mono headset configuration (only the `CFG_TUD_AUDIO_*` values are required
by the library; the descriptor length comes from
`PICO_AUDIO_USB_HEADSET_MONO_DESC_LEN`).

### Building the examples standalone

```bash
cmake -S examples/uac2_headset -B build-uac2 \
  -DPICO_SDK_PATH=/path/to/pico-sdk -DPICO_BOARD=pico
cmake --build build-uac2 -j
# flash build-uac2/uac2_headset.uf2 (hold BOOTSEL while plugging in)

cmake -S examples/pdm_tone -B build-pdm \
  -DPICO_SDK_PATH=/path/to/pico-sdk -DPICO_BOARD=pico
cmake --build build-pdm -j
```

Or build everything from the repository root with the same options.

## Quick start: UAC2 headset (microphone + speaker)

```c
#include "pico/stdlib.h"
#include "bsp/board_api.h"
#include "tusb.h"
#include "pico_audio_adc.h"
#include "pico_audio_adc_correction.h"
#include "pico_audio_pdm.h"
#include "pico_audio_usb.h"
#include "usb_descriptors.h"

static pico_audio_adc_t adc;
static pico_audio_pdm_t pdm;

static void mic_on_block(int16_t *samples, size_t count, void *ctx) {
    (void)ctx;
    tud_audio_write(samples, (uint16_t)(count * sizeof(int16_t)));  // ISR context
}

static void spk_on_sample(int16_t sample, void *ctx) {
    (void)ctx;
    pico_audio_pdm_write(&pdm, sample);
}

static bool spk_tx_ready(void *ctx) {
    (void)ctx;
    return pico_audio_pdm_is_ready(&pdm);
}

int main(void) {
    board_init();

    pico_audio_pdm_init(&pdm, &(pico_audio_pdm_config_t){
        .pio = pio1, .sm = PICO_AUDIO_PDM_SM_AUTO, .pin = 17 });

    pico_audio_adc_config_t cfg = PICO_AUDIO_ADC_CONFIG_DEFAULT(
        26, PICO_AUDIO_ADC_OVERSAMPLE_DEFAULT, PICO_AUDIO_ADC_BIAS_DEFAULT, mic_on_block, NULL);
    cfg.correction_lut = pico_audio_adc_diginterface_lut();
    pico_audio_adc_init(&adc, &cfg);

    pico_audio_usb_init(&(pico_audio_usb_config_t){
        .itf_speaker = ITF_NUM_AUDIO_STREAMING_SPK,
        .itf_microphone = ITF_NUM_AUDIO_STREAMING_MIC,
        .on_tx_sample = spk_on_sample,
        .tx_ready = spk_tx_ready,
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
```

The configuration descriptor in the application uses the library macro (include
`tusb.h` before `pico_audio_usb.h`):

```c
uint8_t const desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, 0x00, 100),
    PICO_AUDIO_USB_HEADSET_MONO_DESCRIPTOR(2, ITF_NUM_AUDIO_CONTROL,
        ITF_NUM_AUDIO_STREAMING_SPK, ITF_NUM_AUDIO_STREAMING_MIC,
        EPNUM_AUDIO_OUT, EPNUM_AUDIO_IN | 0x80),
};
```

It emits three interfaces (audio control, speaker streaming, microphone
streaming) and needs the three consecutive interface numbers passed in, so it
can sit next to CDC or any other function in the same configuration.

## API reference

### `pico_audio_pdm.h`

```c
bool pico_audio_pdm_init(pico_audio_pdm_t *pdm, const pico_audio_pdm_config_t *config);
void pico_audio_pdm_deinit(pico_audio_pdm_t *pdm);

void pico_audio_pdm_write(pico_audio_pdm_t *pdm, int16_t sample);          // blocking
bool pico_audio_pdm_try_write(pico_audio_pdm_t *pdm, int16_t sample);      // non-blocking
bool pico_audio_pdm_is_ready(const pico_audio_pdm_t *pdm);

void pico_audio_pdm_set_mute(pico_audio_pdm_t *pdm, bool mute);
void pico_audio_pdm_set_volume(pico_audio_pdm_t *pdm, uint16_t volume_q16); // 0..65535, linear
void pico_audio_pdm_set_tx_boost(pico_audio_pdm_t *pdm, bool boost);        // 2x, clamped
```

- Config: `{ PIO pio; uint8_t sm (0..3 or PICO_AUDIO_PDM_SM_AUTO); uint8_t pin; }`
- The PIO state machine is clocked from `clk_sys` so the bitrate is exactly
  `PICO_AUDIO_PDM_BITRATE` = **1.536 MHz** (48 kHz x 32) for any system clock.
- The PIO TX FIFO is 8 words deep. `write()` blocks while it is full.
- `deinit()` stops the SM, releases it, removes the PIO program and turns the
  pin back into an input.
- Keep the `pico_audio_pdm_t` instance alive for as long as it is used; state is
  per instance (you can drive more than one PDM output from the same PIO).

### `pico_audio_adc.h`

```c
bool pico_audio_adc_init(pico_audio_adc_t *adc, const pico_audio_adc_config_t *config);
void pico_audio_adc_deinit(pico_audio_adc_t *adc);
```

- Config: `pin` (GPIO 26..29), `oversample` (1..`PICO_AUDIO_ADC_MAX_OVERSAMPLE`,
  default 8), `bias` (measured mid-scale; 2048 = uncalibrated), optional
  `correction_lut` (4096 entries, applied to the raw code before averaging),
  `on_block(samples, count, ctx)` and `ctx`.
- Output block: `PICO_AUDIO_ADC_BLOCK_SAMPLES` = 48 int16 samples (1 ms at 48 kHz),
  delivered from the DMA interrupt. Copy or send the block before returning; the
  buffer is reused. The callback may be `NULL` to discard.
- Conversion: average the oversampled raw codes (masked to 12 bits) -> subtract
  `bias` -> multiply by 16 -> clamp to int16.
- Only **one instance** is supported: the RP2040 has one ADC and the driver
  claims `DMA_IRQ_0` with an exclusive handler and two DMA channels.
- `deinit()` releases the DMA channels, the IRQ and stops the ADC.

### `pico_audio_adc_correction.h`

```c
void pico_audio_adc_build_lut(uint16_t *lut, uint16_t (*correct)(uint16_t raw));
uint16_t pico_audio_adc_diginterface_correct(uint16_t raw);
const uint16_t *pico_audio_adc_diginterface_lut(void);
```

- `pico_audio_adc_diginterface_lut()` lazily builds and returns a 4096-entry LUT
  (8 KB `.bss`, only linked when referenced) from the measured DNL correction
  of the PICO-Diginterface front-end.
- Bring your own table with `pico_audio_adc_build_lut()` and point
  `config.correction_lut` at it; leave it `NULL` for raw samples.

### `pico_audio_usb.h`

```c
void pico_audio_usb_init(const pico_audio_usb_config_t *config);  // before tusb_init()
void pico_audio_usb_task(void);                                   // after tud_task()

bool pico_audio_usb_speaker_streaming(void);
bool pico_audio_usb_mic_streaming(void);
bool pico_audio_usb_muted(void);
uint16_t pico_audio_usb_volume_q16(void);  // linear Q16 gain, mute folded in
int16_t pico_audio_usb_volume_db_q8(void); // raw UAC2 master volume, 1/256 dB
```

- The library implements the TinyUSB callbacks `tud_audio_get_req_entity_cb`,
  `tud_audio_set_req_entity_cb`, `tud_audio_set_itf_cb`,
  `tud_audio_set_itf_close_EP_cb` and `tud_audio_tx_done_pre_load_cb`; do not
  define them in the application.
- Clock source: only 48 kHz. Frequency/validity get requests are answered;
  setting any other rate stalls.
- Speaker feature unit: mute and volume (range -50 dB .. 0 dB, 1 dB step,
  1/256 dB units), master channel. `volume_q16()` is a linear gain 0..65535
  suitable for `pico_audio_pdm_set_volume()`; it is 0 while muted.
- `pico_audio_usb_task()` drains everything the host sent since the last call
  (more than one packet after main-loop jitter), feeds each sample to
  `on_tx_sample`, then keeps calling `on_tx_sample(last_sample)` while
  `tx_ready()` is true. Repeating the last real sample instead of zero turns a
  clock-skew slip into a single-sample phase step rather than a full-amplitude
  zero hole.
- `on_stream_state(speaker_streaming, mic_streaming, ctx)` fires when the host
  selects/deselects an alternate setting; useful for a streaming LED.
- `PICO_AUDIO_USB_ENTITY_*` constants match the descriptor macro. The macro
  uses one clock source shared by microphone and speaker, 16-bit PCM mono on
  both directions, an adaptive OUT endpoint and an asynchronous IN endpoint.
- The microphone path is not inside the library: call `tud_audio_write()` from
  `pico_audio_adc`'s `on_block` (or from your own audio source).

## Examples

| Example | Target | What it shows |
| --- | --- | --- |
| [`examples/pdm_tone`](examples/pdm_tone) | `pico_audio` | 1 kHz sine on GPIO 17 via PDM, no USB, blocking writes paced by the PIO FIFO |
| [`examples/uac2_headset`](examples/uac2_headset) | `pico_audio_usb` | ADC GPIO 26 -> USB microphone, USB speaker -> PDM GPIO 17, mute/volume from the host applied to the output |

Both build to a `.uf2`; hold BOOTSEL while plugging the Pico and copy the file
to the mass-storage device. `pdm_tone` needs an RC low-pass (e.g. 1 kOhm +
10 nF) on GPIO 17 to recover an analog signal. `uac2_headset` enumerates as a
USB audio device named *PICO Audio Headset* (TinyUSB example VID `0xCafe`).

## The TinyUSB patch

On TinyUSB 0.18.0 (the version bundled with Pico SDK 2.2.0 / 2.3.1) the RP2040
DPRAM allocator only bumps a pointer forward and never frees per endpoint. Every
UAC2 `SET_INTERFACE` cycle (host starting/stopping audio) leaks DPRAM until the
allocator's assert trips and the ISO endpoints hang. `patches/` replaces the
RP2040 DCD/PHY files with a bitmap allocator that frees per endpoint and the
newer upstream transfer engine.

With `PICOAUDIOLIB_PATCH_TINYUSB=ON` (default) the files are copied over
`${PICO_SDK_PATH}/lib/tinyusb/src/portable/raspberrypi/rp2040/` at configure
time, exactly like the original PICO-Diginterface build did. Do not turn it off
on TinyUSB 0.18.0. Revisit once a released TinyUSB (> 0.18.0) contains the fix
([tinyusb#3213](https://github.com/hathach/tinyusb/issues/3213)); then prefer an
external TinyUSB via `PICO_TINYUSB_PATH`.

## Limitations

- **48 kHz, mono, 16-bit PCM only.** Sample-rate requests other than 48 kHz are
  rejected; the PDM bitrate and ADC clock divisor assume 48 kHz.
- **`pico_audio_adc` is single-instance** and owns `DMA_IRQ_0` plus two DMA
  channels. The ADC clock divider is global to the ADC, so a second instance
  would have to use the same oversampling factor (and is rejected anyway).
- **`pico_audio_usb` is one UAC2 mono headset per USB configuration**, one
  clock source, no interrupt endpoint, no feedback endpoint (the mic IN
  endpoint is asynchronous). TinyUSB supports one audio function, so the
  descriptor is one headset; put CDC or other functions next to it in your own
  configuration descriptor.
- **The library does not implement microphone controls, gain/AGC or DSP** -
  only PDM mute/volume/boost. The ADC gain is fixed (x16 after averaging).
- **The TinyUSB patch modifies the Pico SDK tree.** Builds against a shared or
  read-only SDK need `PICOAUDIOLIB_PATCH_TINYUSB=OFF` plus an already-patched
  (or newer) TinyUSB.
- No hardware tests run in CI; the workflow only builds both examples.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).

PICOAudioLib was extracted from the audio framework of
[PICO-Diginterface](https://github.com/SoxxZ/PICO-Diginterface) (also GPL-3.0).
TinyUSB patches under `patches/` come from TinyUSB (MIT) and are redistributed
under its own license; the Pico SDK import script belongs to the Raspberry Pi
Pico SDK (BSD-3-Clause).
