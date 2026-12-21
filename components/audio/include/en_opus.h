// components/audio/include/en_opus.h
// Thin, alloc-bounded wrapper around the managed libopus encoder (design §5).
// Lives in the reusable audio component so the Opus dependency stays behind one
// header; main only sees en_opus_*. Encoding is CPU-bound and must run off the
// capture/LVGL threads (a dedicated worker task).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    void *enc;          // OpusEncoder* (kept opaque: header pulls in no opus types)
    int   sample_rate;  // 16000
    int   channels;     // 1 (mono)
    int   frame_samples;// samples per encode call (20 ms @ 16k = 320)
} en_opus_t;

// Create a VOIP-application mono encoder at frame_ms length and cbr bitrate_bps.
// Returns false if libopus rejected the configuration (bad rate/frame/bitrate).
bool en_opus_init(en_opus_t *e, int sample_rate, int frame_ms, int bitrate_bps);

// Release the encoder. Safe to call on an uninitialised struct.
void en_opus_destroy(en_opus_t *e);

// Encode exactly e->frame_samples int16 mono samples into dst[0..dst_cap).
// Returns the number of Opus bytes produced, or -1 on error. Callers must pass a
// frame of exactly frame_samples; a short frame is undefined here.
int en_opus_encode(en_opus_t *e, const int16_t *pcm, uint8_t *dst, int dst_cap);
