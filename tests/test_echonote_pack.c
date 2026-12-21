// tests/test_echonote_pack.c — host test for the Opus-frame block packer.
#include <assert.h>
#include <string.h>

#include "en_pack.h"

#define FR_LEN 40u
#define NEED   (FR_LEN + 2u)                 // 42 bytes per frame in a block
#define PER_BLOCK (EN_BLK_PAYLOAD_MAX / NEED) // 97 frames fit per block

typedef struct {
    size_t       blocks;
    en_block_hdr_t hdr[8];
    uint8_t      payload[8][EN_BLK_PAYLOAD_MAX];
    size_t       payload_len[8];
    int          reject_times; // cb returns false this many calls before accepting
} sink_t;

static bool collect(const en_block_hdr_t *h, const uint8_t *pl, size_t len, void *user) {
    sink_t *s = (sink_t *)user;
    if (s->reject_times > 0) {
        s->reject_times--;
        return false;
    }
    assert(s->blocks < 8);
    s->hdr[s->blocks] = *h;
    memcpy(s->payload[s->blocks], pl, len);
    s->payload_len[s->blocks] = len;
    s->blocks++;
    return true;
}

static void frame_pattern(uint8_t *b) {
    for (size_t j = 0; j < FR_LEN; j++) b[j] = (uint8_t)(j + 1);
}

static void test_empty_flush_noop(void) {
    en_pack_t p;
    sink_t s = {0};
    en_pack_init(&p, 5, 1000, 320);
    assert(en_pack_flush(&p, collect, &s) == 0);
    assert(s.blocks == 0);
}

static void test_sequence_and_timeline(void) {
    en_pack_t p;
    sink_t s = {0};
    uint8_t f[FR_LEN];
    frame_pattern(f);
    en_pack_init(&p, 7, 1000, 320);

    for (int i = 0; i < 3; i++) assert(en_pack_add_frame(&p, f, FR_LEN, collect, &s) == 0);
    assert(s.blocks == 0); // nothing flushed yet
    assert(en_pack_pending_frames(&p) == 3);
    assert(en_pack_pending_bytes(&p) == 3 * NEED);
    assert(en_pack_flush(&p, collect, &s) == 0);

    assert(s.blocks == 1);
    assert(s.hdr[0].sequence == 7);
    assert(s.hdr[0].sample_offset == 1000);
    assert(s.hdr[0].frame_count == 3);
    assert(s.hdr[0].payload_len == 3 * NEED);
    // Payload framing: u16 LE length prefix then bytes, repeated.
    const uint8_t *pl = s.payload[0];
    assert(pl[0] == FR_LEN && pl[1] == 0);
    for (size_t j = 0; j < FR_LEN; j++) assert(pl[2 + j] == (uint8_t)(j + 1));

    // Second block starts after 3*320 samples.
    assert(en_pack_add_frame(&p, f, FR_LEN, collect, &s) == 0);
    assert(en_pack_flush(&p, collect, &s) == 0);
    assert(s.blocks == 2);
    assert(s.hdr[1].sequence == 8);
    assert(s.hdr[1].sample_offset == 1000 + 3 * 320);
    assert(s.hdr[1].frame_count == 1);
}

static void test_overflow_flushes_mid_add(void) {
    en_pack_t p;
    sink_t s = {0};
    uint8_t f[FR_LEN];
    frame_pattern(f);
    en_pack_init(&p, 0, 0, 320);

    size_t total = PER_BLOCK * 2 + 6; // two full blocks + 6
    for (size_t i = 0; i < total; i++) {
        assert(en_pack_add_frame(&p, f, FR_LEN, collect, &s) == 0);
    }
    assert(s.blocks == 2); // two flushed while filling the third
    assert(en_pack_pending_frames(&p) == 6);
    assert(en_pack_flush(&p, collect, &s) == 0);
    assert(s.blocks == 3);

    assert(s.hdr[0].frame_count == PER_BLOCK);
    assert(s.hdr[1].frame_count == PER_BLOCK);
    assert(s.hdr[2].frame_count == 6);
    assert(s.hdr[0].sequence == 0 && s.hdr[1].sequence == 1 && s.hdr[2].sequence == 2);
    assert(s.hdr[1].sample_offset == (uint64_t)PER_BLOCK * 320);
    assert(s.hdr[2].sample_offset == (uint64_t)(PER_BLOCK * 2) * 320);

    // Reassemble every frame byte-exact across all blocks.
    size_t seen = 0;
    for (size_t b = 0; b < 3; b++) {
        size_t off = 0;
        while (off < s.payload_len[b]) {
            uint16_t l = (uint16_t)(s.payload[b][off] | (s.payload[b][off + 1] << 8));
            off += 2;
            assert(l == FR_LEN);
            for (uint16_t j = 0; j < l; j++) assert(s.payload[b][off + j] == (uint8_t)(j + 1));
            off += l;
            seen++;
        }
    }
    assert(seen == total);
}

static void test_oversized_frame_rejected(void) {
    en_pack_t p;
    sink_t s = {0};
    en_pack_init(&p, 0, 0, 320);
    static uint8_t big[EN_BLK_PAYLOAD_MAX];
    memset(big, 0x33, sizeof(big));
    // len 4095 -> need 4097 > payload max: impossible, rejected, state unchanged.
    assert(en_pack_add_frame(&p, big, 4095, collect, &s) == -1);
    assert(en_pack_pending_frames(&p) == 0);
    // len 4094 -> need exactly 4096: valid as its own (single-frame) block.
    assert(en_pack_add_frame(&p, big, 4094, collect, &s) == 0);
    assert(en_pack_pending_frames(&p) == 1);
    assert(en_pack_flush(&p, collect, &s) == 0);
    assert(s.blocks == 1 && s.hdr[0].frame_count == 1 && s.hdr[0].payload_len == 4096);
}

static void test_backpressure_retries(void) {
    en_pack_t p;
    sink_t s = {0};
    s.reject_times = 1; // first flush attempt is refused
    uint8_t f[FR_LEN];
    frame_pattern(f);
    en_pack_init(&p, 0, 0, 320);
    // Fill one block, then the next add tries to flush and hits backpressure.
    for (size_t i = 0; i < PER_BLOCK; i++) assert(en_pack_add_frame(&p, f, FR_LEN, collect, &s) == 0);
    assert(en_pack_pending_frames(&p) == PER_BLOCK);
    int rc = en_pack_add_frame(&p, f, FR_LEN, collect, &s);
    assert(rc == -2);                          // refused
    assert(en_pack_pending_frames(&p) == PER_BLOCK); // the 98th frame NOT buffered
    // Now the callback accepts; the flush + append succeed.
    assert(en_pack_add_frame(&p, f, FR_LEN, collect, &s) == 0);
    assert(s.blocks == 1);
    assert(en_pack_pending_frames(&p) == 1);
}

int main(void) {
    test_empty_flush_noop();
    test_sequence_and_timeline();
    test_overflow_flushes_mid_add();
    test_oversized_frame_rejected();
    test_backpressure_retries();
    return 0;
}
