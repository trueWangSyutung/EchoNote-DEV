// tests/test_echonote_pcm_ring.c — host test for the capture->encoder PCM ring.
#include <assert.h>
#include <string.h>

#include "en_pcm_ring.h"

#define FRAME 640u    // 20 ms @ 16 kHz / int16 / mono
// Power-of-two only (no multiple-of-FRAME requirement); 8192 holds floor(8192/640)=12 frames.
#define RING_CAP 8192u

static void fill_pattern(uint8_t *p, size_t n, uint8_t seed) {
    for (size_t i = 0; i < n; i++) p[i] = (uint8_t)((i + seed) & 0xFF);
}

static void test_init_rejects_bad_args(void) {
    static uint8_t buf[RING_CAP];
    en_pcm_ring_t r;
    assert(!en_pcm_ring_init(&r, buf, 4096, 0));       // zero frame
    assert(!en_pcm_ring_init(&r, buf, 4000, FRAME));   // not a power of two
    assert(!en_pcm_ring_init(&r, buf, 640, FRAME));    // fewer than 2 frames
    assert(en_pcm_ring_init(&r, buf, RING_CAP, FRAME));
    assert(en_pcm_ring_level(&r) == 0);
    assert(en_pcm_ring_space(&r) == RING_CAP);
}

static void test_roundtrip_wrap(void) {
    static uint8_t buf[RING_CAP];
    en_pcm_ring_t r;
    assert(en_pcm_ring_init(&r, buf, RING_CAP, FRAME));

    // Push enough frames that the free-running head wraps the physical buffer
    // several times, draining one frame per iteration to interleave read wrap.
    uint8_t src[FRAME], dst[FRAME];
    size_t total_frames = RING_CAP / FRAME; // 12
    for (size_t f = 0; f < total_frames * 3; f++) { // 36 frames, ~2.8x wrap
        fill_pattern(src, sizeof(src), (uint8_t)f);
        assert(en_pcm_ring_write(&r, src, sizeof(src)) == 1);
        assert(en_pcm_ring_read_frame(&r, dst));
        assert(memcmp(src, dst, FRAME) == 0);
    }
    assert(r.dropped == 0);
    assert(!r.overrun);
}

static void test_bulk_fill_drain(void) {
    static uint8_t buf[RING_CAP];
    en_pcm_ring_t r;
    assert(en_pcm_ring_init(&r, buf, RING_CAP, FRAME));
    size_t frames = RING_CAP / FRAME; // 12 — the residual 512 B cannot hold a frame

    uint8_t pattern[RING_CAP];
    fill_pattern(pattern, sizeof(pattern), 7);
    size_t wrote = en_pcm_ring_write(&r, pattern, frames * FRAME);
    assert(wrote == frames);
    assert(en_pcm_ring_space(&r) < FRAME); // full to the frame granularity

    uint8_t out[RING_CAP];
    for (size_t i = 0; i < frames; i++) {
        assert(en_pcm_ring_read_frame(&r, out + i * FRAME));
    }
    assert(memcmp(out, pattern, frames * FRAME) == 0);
    assert(!en_pcm_ring_read_frame(&r, out)); // now empty
}

static void test_wrap_across_boundary(void) {
    // Force the head near the physical end, then write a batch that straddles
    // the wrap point, and verify byte-exact recovery.
    static uint8_t buf[RING_CAP];
    en_pcm_ring_t r;
    assert(en_pcm_ring_init(&r, buf, RING_CAP, FRAME));

    uint8_t src[FRAME], dst[FRAME];
    // Advance head so the next frame starts 1 frame before the physical end.
    size_t pre = RING_CAP / FRAME - 1; // 11
    for (size_t i = 0; i < pre; i++) {
        fill_pattern(src, sizeof(src), (uint8_t)i);
        assert(en_pcm_ring_write(&r, src, FRAME) == 1);
        assert(en_pcm_ring_read_frame(&r, dst)); // keep ring shallow, head keeps advancing
    }
    // head now sits at physical offset pre*FRAME; write one more -> lands last,
    // then next write wraps. Read one to free a slot.
    fill_pattern(src, sizeof(src), 99);
    assert(en_pcm_ring_write(&r, src, FRAME) == 1);
    assert(en_pcm_ring_read_frame(&r, dst));
    // One more frame: physical offset is at (pre+1)*FRAME = 7680, +640 = 8320 > 8192, wraps.
    fill_pattern(src, sizeof(src), 42);
    assert(en_pcm_ring_write(&r, src, FRAME) == 1);
    assert(en_pcm_ring_read_frame(&r, dst));
    assert(memcmp(src, dst, FRAME) == 0); // straddled copy verified
}

static void test_overflow_drops_frames(void) {
    static uint8_t buf[RING_CAP];
    en_pcm_ring_t r;
    assert(en_pcm_ring_init(&r, buf, RING_CAP, FRAME));
    size_t frames = RING_CAP / FRAME;

    uint8_t big[(RING_CAP / FRAME + 1) * FRAME]; // frames+1
    fill_pattern(big, sizeof(big), 1);
    size_t wrote = en_pcm_ring_write(&r, big, sizeof(big));
    assert(wrote == frames);         // only capacity written
    assert(r.overrun);
    assert(r.dropped == FRAME);      // exactly the refused frame

    // Partial trailing bytes (< one frame) must not be counted or stored.
    en_pcm_ring_reset(&r);
    assert(en_pcm_ring_level(&r) == 0);
    wrote = en_pcm_ring_write(&r, big, FRAME + 5);
    assert(wrote == 1);
    assert(en_pcm_ring_level(&r) == FRAME);
}

static void test_read_blocks_until_frame(void) {
    static uint8_t buf[RING_CAP];
    en_pcm_ring_t r;
    assert(en_pcm_ring_init(&r, buf, RING_CAP, FRAME));
    uint8_t dst[FRAME];
    assert(!en_pcm_ring_read_frame(&r, dst));
    uint8_t small[FRAME - 1];
    memset(small, 0xAA, sizeof(small));
    assert(en_pcm_ring_write(&r, small, sizeof(small)) == 0);
    assert(!en_pcm_ring_read_frame(&r, dst));
}

int main(void) {
    test_init_rejects_bad_args();
    test_roundtrip_wrap();
    test_bulk_fill_drain();
    test_wrap_across_boundary();
    test_overflow_drops_frames();
    test_read_blocks_until_frame();
    return 0;
}
