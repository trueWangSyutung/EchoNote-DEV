// components/audio/en_pcm_ring.c
#include "en_pcm_ring.h"

#include <string.h>

static bool is_pow2(size_t v) { return v && (v & (v - 1)) == 0; }

bool en_pcm_ring_init(en_pcm_ring_t *r, uint8_t *buf, size_t cap, size_t frame_bytes) {
    if (!r || !buf || !is_pow2(cap) || frame_bytes == 0) {
        return false;
    }
    // Free-running counters + a power-of-two mask mean a frame may straddle the
    // physical end and is copied in two segments, so the capacity need NOT be a
    // multiple of frame_bytes — only large enough to hold at least two frames.
    if (cap < frame_bytes * 2u) {
        return false;
    }
    r->buf = buf;
    r->cap = cap;
    r->frame_bytes = frame_bytes;
    r->head = 0;
    r->tail = 0;
    r->dropped = 0;
    r->overrun = false;
    return true;
}

size_t en_pcm_ring_level(const en_pcm_ring_t *r) {
    return r->head - r->tail;
}

size_t en_pcm_ring_space(const en_pcm_ring_t *r) {
    return r->cap - (r->head - r->tail);
}

// Copy `len` bytes into the physical buffer starting at physical offset `off`,
// wrapping once at the end. Only ever called with len <= cap.
static void copy_in(uint8_t *buf, size_t cap, size_t off, const uint8_t *src, size_t len) {
    size_t first = cap - off; // bytes available before the wrap point
    if (first >= len) {
        memcpy(buf + off, src, len);
    } else {
        memcpy(buf + off, src, first);
        memcpy(buf, src + first, len - first);
    }
}

static void copy_out(const uint8_t *buf, size_t cap, size_t off, uint8_t *dst, size_t len) {
    size_t first = cap - off;
    if (first >= len) {
        memcpy(dst, buf + off, len);
    } else {
        memcpy(dst, buf + off, first);
        memcpy(dst + first, buf, len - first);
    }
}

size_t en_pcm_ring_write(en_pcm_ring_t *r, const uint8_t *src, size_t len) {
    if (!src) {
        return 0;
    }
    size_t wanted_frames = len / r->frame_bytes;      // ignore any trailing partial frame
    size_t free_frames = en_pcm_ring_space(r) / r->frame_bytes;
    size_t n = wanted_frames < free_frames ? wanted_frames : free_frames;

    if (n < wanted_frames) {
        r->overrun = true;
        r->dropped += (wanted_frames - n) * r->frame_bytes;
    }

    size_t bytes = n * r->frame_bytes;
    if (bytes) {
        size_t off = r->head & (r->cap - 1);
        copy_in(r->buf, r->cap, off, src, bytes);
        r->head += bytes;
    }
    return n;
}

bool en_pcm_ring_read_frame(en_pcm_ring_t *r, uint8_t *dst) {
    if (en_pcm_ring_level(r) < r->frame_bytes) {
        return false;
    }
    size_t off = r->tail & (r->cap - 1);
    copy_out(r->buf, r->cap, off, dst, r->frame_bytes);
    r->tail += r->frame_bytes;
    return true;
}

void en_pcm_ring_reset(en_pcm_ring_t *r) {
    r->head = 0;
    r->tail = 0;
    r->dropped = 0;
    r->overrun = false;
}
