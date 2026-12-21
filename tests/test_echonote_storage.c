// tests/test_echonote_storage.c — host test for block format (§6.2) + ACK (§7.3).
#include <assert.h>
#include <string.h>

#include "echonote_crc.h"
#include "echonote_block.h"
#include "echonote_ack.h"

static void test_crc32_known_vector(void) {
    // Standard CRC-32 of "123456789" == 0xCBF43926.
    assert(en_crc32("123456789", 9) == 0xCBF43926u);
    assert(en_crc32("", 0) == 0x00000000u);
}

static void test_block_roundtrip(void) {
    uint8_t payload[100];
    for (size_t i = 0; i < sizeof(payload); i++) payload[i] = (uint8_t)(i * 3 + 7);
    en_block_hdr_t h = {
        .version = EN_BLK_VERSION, .flags = 0, .sequence = 42,
        .sample_offset = 0x1122334455667788ull, .frame_count = 50,
        .payload_len = (uint16_t)sizeof(payload),
    };
    uint8_t crcbuf[4];
    uint32_t c = en_crc32(payload, sizeof(payload));
    crcbuf[0] = (uint8_t)c; crcbuf[1] = (uint8_t)(c >> 8);
    crcbuf[2] = (uint8_t)(c >> 16); crcbuf[3] = (uint8_t)(c >> 24);

    uint8_t buf[EN_BLK_HEADER_SIZE + sizeof(payload) + 4 + 4];
    size_t n = en_block_serialize(&h, payload, crcbuf, buf, sizeof(buf));
    assert(n == EN_BLK_HEADER_SIZE + sizeof(payload) + 4);

    // Append commit tail (as the storage worker would after fsync).
    uint32_t commit = EN_BLK_COMMIT;
    memcpy(buf + n, &commit, 4); // host is LE on x86; parse uses rd32 anyway

    en_block_hdr_t out; bool commit_ok = false;
    assert(en_block_parse(buf, n + 4, &out, &commit_ok));
    assert(commit_ok);
    assert(out.sequence == 42);
    assert(out.sample_offset == h.sample_offset);
    assert(out.payload_len == h.payload_len);
    assert(out.frame_count == 50);
}

static void test_block_detects_corruption(void) {
    uint8_t payload[16] = {0};
    en_block_hdr_t h = { .version = EN_BLK_VERSION, .flags = 0, .sequence = 1,
                         .sample_offset = 0, .frame_count = 1, .payload_len = 16 };
    uint8_t crcbuf[4] = {1,2,3,4};
    uint8_t buf[64];
    size_t n = en_block_serialize(&h, payload, crcbuf, buf, sizeof(buf));
    assert(n > 0);
    buf[EN_BLK_HEADER_SIZE + 3] ^= 0xFF; // flip a payload byte (header crc unaffected)
    en_block_hdr_t out; bool cok;
    // but full-body integrity is the payload CRC, checked by storage layer.
    // header parse must still succeed structurally:
    assert(en_block_parse(buf, n, &out, &cok));
    assert(!cok); // no commit tail -> torn/uncommitted

    // Corrupt the header itself -> header_crc32 must reject.
    buf[6] ^= 0x80; // sequence byte
    assert(!en_block_parse(buf, n, &out, &cok));
}

static void test_block_rejects_oversize(void) {
    en_block_hdr_t h = { .version = EN_BLK_VERSION, .flags = 0, .sequence = 1,
                         .sample_offset = 0, .frame_count = 1,
                         .payload_len = EN_BLK_PAYLOAD_MAX + 1 };
    uint8_t dummy[1] = {0};
    assert(en_block_serialize(&h, dummy, NULL, dummy, sizeof(dummy)) == (size_t)-1);
}

static void test_ack_contiguous(void) {
    en_ack_state_t st = { .durable = EN_ACK_NONE };
    assert(en_ack_apply(&st, 10, 0) == 10);
    assert(en_ack_covers(&st, 10));
    assert(!en_ack_covers(&st, 11));
}

static void test_ack_none_sentinel(void) {
    // 0xFFFFFFFF means "nothing contiguous" — never becomes a huge watermark and
    // the bitmap cannot fabricate progress from a NONE base.
    en_ack_state_t st = { .durable = EN_ACK_NONE };
    assert(en_ack_apply(&st, EN_ACK_NONE, 0xFFFFFFFFu) == EN_ACK_NONE);
    assert(!en_ack_covers(&st, 0));
}

static void test_ack_bitmap_no_gap_jump(void) {
    en_ack_state_t st = { .durable = EN_ACK_NONE };
    // base 4, bits set at +1,+2 then a gap, then a high bit -> must stop at 6.
    uint32_t bm = 0x1 | 0x2;         // bits 0,1 set; bit 2 clear
    bm |= (1u << 20);                // far bit must be ignored past the gap
    assert(en_ack_apply(&st, 4, bm) == 6u);
    // full 32-bit run extends exactly 32 past base.
    en_ack_state_t st2 = { .durable = EN_ACK_NONE };
    assert(en_ack_apply(&st2, 0, 0xFFFFFFFFu) == 32u);
}

static void test_ack_monotonic(void) {
    en_ack_state_t st = { .durable = EN_ACK_NONE };
    en_ack_apply(&st, 20, 0);
    assert(en_ack_apply(&st, 5, 0) == 20u); // stale ACK never regresses
}

int main(void) {
    test_crc32_known_vector();
    test_block_roundtrip();
    test_block_detects_corruption();
    test_block_rejects_oversize();
    test_ack_contiguous();
    test_ack_none_sentinel();
    test_ack_bitmap_no_gap_jump();
    test_ack_monotonic();
    return 0;
}
