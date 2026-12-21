// components/audio/include/en_pcm_ring.h
// Single-producer / single-consumer PCM byte ring between the I2S capture task
// and the Opus encoder task (design doc §10: audio_capture -> audio_encode).
//
// Pure logic: no ESP-IDF dependency, so the framing/overflow behaviour is
// host-unit-testable. On the device the producer is the capture task and the
// consumer is the encoder task; head/tail are volatile so each task sees the
// other's published index without a mutex (ESP32-C3 is single-core, so a plain
// store-then-visible ordering is sufficient once the counters are volatile).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t       *buf;
    size_t         cap;        // power-of-two byte capacity, set at init
    size_t         frame_bytes;// one encoder frame in bytes (e.g. 640 = 20ms*16k*int16*mono)
    size_t         head;       // producer write cursor (capture task owns)
    size_t         tail;       // consumer read cursor (encoder task owns)
    size_t         dropped;    // bytes rejected because the ring was full
    bool           overrun;    // sticky: set whenever a write was truncated
} en_pcm_ring_t;

// Bind a caller-owned buffer to the ring. cap MUST be a power of two (used for
// the wrap mask) and at least two frames; frame_bytes MUST be non-zero. A frame
// may straddle the physical end and is copied in two segments, so cap need not
// be a multiple of frame_bytes. Returns false on bad arguments.
bool en_pcm_ring_init(en_pcm_ring_t *r, uint8_t *buf, size_t cap, size_t frame_bytes);

// Bytes currently readable (producer-published level).
size_t en_pcm_ring_level(const en_pcm_ring_t *r);

// Bytes currently free for the producer.
size_t en_pcm_ring_space(const en_pcm_ring_t *r);

// Producer side. Writes as many of the `len` bytes as free space allows,
// never splitting a frame across the point where space runs out: it writes a
// whole number of frames only. Returns the number of complete frames written;
// sets r->overrun and bumps r->dropped when it had to refuse whole frames.
size_t en_pcm_ring_write(en_pcm_ring_t *r, const uint8_t *src, size_t len);

// Consumer side. Copies exactly frame_bytes into dst if a full frame is
// available; returns false (and leaves the ring untouched) otherwise.
bool en_pcm_ring_read_frame(en_pcm_ring_t *r, uint8_t *dst);

// Discard all buffered data (used when restarting a recording session).
void en_pcm_ring_reset(en_pcm_ring_t *r);
