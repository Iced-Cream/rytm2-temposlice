/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host stand-in for the SDK's samples.h (tests/table_test.c). */
#ifndef STUB_SAMPLES_H
#define STUB_SAMPLES_H
#include <stdint.h>
struct core_sample_audio {
    const int16_t *data;
    uint32_t frames;
    uint32_t rate;
};
int32_t core_sample_slot_audio(int32_t slot, struct core_sample_audio *out);
#endif
