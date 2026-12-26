#ifndef USB_DESCRIPTORS_H_
#define USB_DESCRIPTORS_H_

#include "pico_audio_usb.h"

enum {
    ITF_NUM_AUDIO_CONTROL = 0,
    ITF_NUM_AUDIO_STREAMING_SPK,
    ITF_NUM_AUDIO_STREAMING_MIC,
    ITF_NUM_TOTAL
};

#endif /* USB_DESCRIPTORS_H_ */
