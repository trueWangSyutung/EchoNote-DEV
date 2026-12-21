// tests/test_echonote_frame.c — host test for BLE fragmentation (§7.3).
#include <assert.h>
#include <string.h>
#include <stdlib.h>

#include "echonote_frame.h"

typedef struct {
    size_t fragments;
    size_t bytes_seen;
    uint8_t staging[EN_BLOCK_MAX_BYTES];
    en_reasm_t reasm;
    uint16_t last_mtu;
} sink_t;

static bool sink_emit(const en_frag_header_t *h, const uint8_t *payload,
                      size_t payload_len, void *user) {
    sink_t *s = (sink_t *)user;
    uint8_t hdr[EN_FRAG_HEADER_SIZE];
    en_frag_header_encode(h, hdr);
    en_frag_header_t back;
    assert(en_frag_header_decode(hdr, sizeof(hdr), &back));
    assert(back.block_seq == h->block_seq);
    assert(back.total_len == h->total_len);
    assert(back.fragment_offset == h->fragment_offset);
    // Reassemble as if the phone received this fragment.
    memcpy(s->staging + h->fragment_offset, payload, payload_len);
    int rc = en_reasm_feed(&s->reasm, h, payload_len);
    assert(rc >= 0);
    s->fragments++;
    s->bytes_seen += payload_len;
    return true;
}

static void test_max_payload(void) {
    assert(en_frag_max_payload(15) == 0);             // header+att exactly, no room
    assert(en_frag_max_payload(16) == 1);
    assert(en_frag_max_payload(247) == 232);          // design doc value
    assert(en_frag_max_payload(100) == 85);
}

static void test_roundtrip_small(void) {
    uint8_t block[100];
    for (size_t i = 0; i < sizeof(block); i++) block[i] = (uint8_t)(i * 7 + 1);
    sink_t s = {0};
    memset(&s.reasm, 0, sizeof(s.reasm));
    size_t n = en_frag_emit_block(0x1234, 42, 247, block, sizeof(block), false,
                                  sink_emit, &s);
    assert(n == 1); // 100 < 232
    assert(s.reasm.total_len == 100);
    assert(en_reasm_is_complete(&s.reasm));
    assert(memcmp(s.staging, block, sizeof(block)) == 0);
}

static void test_roundtrip_multi(void) {
    // A block larger than one MTU forces START/MIDDLE/END fragmentation.
    size_t len = 1000;
    uint8_t *block = malloc(len);
    assert(block);
    for (size_t i = 0; i < len; i++) block[i] = (uint8_t)(i ^ 0x5A);
    sink_t s = {0};
    memset(&s.reasm, 0, sizeof(s.reasm));
    size_t n = en_frag_emit_block(1, 999, 100, block, len, false, sink_emit, &s);
    // max payload at mtu 100 = 100-3-12 = 85 -> ceil(1000/85) = 12 fragments
    assert(n == 12);
    assert(en_reasm_is_complete(&s.reasm));
    assert(s.reasm.received == len);
    assert(memcmp(s.staging, block, len) == 0);
    free(block);
}

static void test_flags_start_end(void) {
    // A multi-fragment block marks first START and last END; reassembly only
    // reports complete once both are seen and coverage is full.
    uint8_t block[300];
    for (size_t i = 0; i < sizeof(block); i++) block[i] = (uint8_t)i;
    sink_t s = {0};
    memset(&s.reasm, 0, sizeof(s.reasm));
    size_t n = en_frag_emit_block(7, 5, 247, block, sizeof(block), true, sink_emit, &s);
    assert(n == 2); // 300 bytes / 232 -> 2 frags
    assert(s.reasm.saw_start && s.reasm.saw_end);
    assert(en_reasm_is_complete(&s.reasm));
}

static void test_reasm_rejects_oversize(void) {
    en_reasm_t r = {0};
    en_frag_header_t h = {
        .version = EN_FRAME_VERSION, .flags = EN_FRAG_FLAG_START | EN_FRAG_FLAG_END,
        .stream_id = 1, .block_seq = 1, .fragment_offset = 0, .total_len = 10,
    };
    // 20-byte payload with total_len 10 -> end=20 > 10 => reject
    assert(en_reasm_feed(&r, &h, 20) == -1);
}

static void test_reasm_rejects_bad_start(void) {
    en_reasm_t r = {0};
    en_frag_header_t h = {
        .version = EN_FRAME_VERSION, .flags = EN_FRAG_FLAG_START,
        .stream_id = 1, .block_seq = 1, .fragment_offset = 4, .total_len = 20,
    };
    assert(en_reasm_feed(&r, &h, 4) == -1); // START not at offset 0
}

static void test_incomplete_not_complete(void) {
    en_reasm_t r = {0};
    en_frag_header_t h = {
        .version = EN_FRAME_VERSION, .flags = EN_FRAG_FLAG_START,
        .stream_id = 1, .block_seq = 7, .fragment_offset = 0, .total_len = 100,
    };
    assert(en_reasm_feed(&r, &h, 50) == 0); // half covered, no END
    assert(!en_reasm_is_complete(&r));
}

static void test_decode_rejects_unknown_version(void) {
    uint8_t hdr[EN_FRAG_HEADER_SIZE] = {0};
    hdr[0] = 2; // wrong version
    en_frag_header_t out;
    assert(!en_frag_header_decode(hdr, sizeof(hdr), &out));
}

int main(void) {
    test_max_payload();
    test_roundtrip_small();
    test_roundtrip_multi();
    test_flags_start_end();
    test_reasm_rejects_oversize();
    test_reasm_rejects_bad_start();
    test_incomplete_not_complete();
    test_decode_rejects_unknown_version();
    return 0;
}
