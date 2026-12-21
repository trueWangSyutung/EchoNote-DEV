// tests/test_echonote_gatt.c — host test for the GATT contract + TLV codec.
#include <assert.h>
#include <string.h>

#include "echonote_gatt.h"

static void test_uuid_derivation(void) {
    // Base first field is a9e10000; the short number fills the low 16 bits.
    uint8_t u[16];
    en_uuid128_for(EN_SVC_DEVICE, u);
    assert(u[0] == 0xA9 && u[1] == 0xE1 && u[2] == 0x00 && u[3] == 0x01);
    assert(u[4] == 0x6C && u[5] == 0x42 && u[6] == 0x4E && u[7] == 0x1B);
    assert(u[8] == 0x9D && u[9] == 0x23 && u[10] == 0x53 && u[11] == 0xE6);
    assert(u[12] == 0 && u[13] == 0 && u[14] == 0 && u[15] == 0);

    en_uuid128_for(EN_CHAR_DEV_INFO, u);
    assert(u[2] == 0x01 && u[3] == 0x01); // a9e10101-...
    en_uuid128_for(EN_CHAR_OTA_STAT, u);
    assert(u[2] == 0x05 && u[3] == 0x02); // a9e10502-...

    // The shared base constant must remain the pristine value.
    assert(EN_UUID_BASE128[2] == 0x00 && EN_UUID_BASE128[3] == 0x00);
}

static void test_ctrl_roundtrip(void) {
    en_ctrl_msg_t in = {0}, out;
    in.version = EN_CTRL_PROTOCOL_VERSION;
    in.request_id = 0xDEADBEEFu;
    in.opcode = EN_OP_START;
    in.payload_len = 3;
    in.payload[0] = 0x11;
    in.payload[1] = 0x22;
    in.payload[2] = 0x33;
    uint8_t buf[EN_CTRL_MAX_FRAME];
    size_t n = en_ctrl_encode(&in, buf, sizeof(buf));
    assert(n == EN_CTRL_HEADER_SIZE + 3);
    // Little-endian request_id spot check.
    assert(buf[1] == 0xEF && buf[2] == 0xBE && buf[3] == 0xAD && buf[4] == 0xDE);
    assert(buf[5] == 0x10 && buf[6] == 0x00); // opcode LE
    assert(en_ctrl_decode(buf, n, &out) == 0);
    assert(out.request_id == 0xDEADBEEFu);
    assert(out.opcode == EN_OP_START);
    assert(out.payload_len == 3);
    assert(memcmp(out.payload, "\x11\x22\x33", 3) == 0);
}

static void test_ctrl_empty_payload(void) {
    en_ctrl_msg_t in = {0}, out;
    in.version = EN_CTRL_PROTOCOL_VERSION;
    in.request_id = 1;
    in.opcode = EN_OP_GET_INFO;
    in.payload_len = 0;
    uint8_t buf[16];
    assert(en_ctrl_encode(&in, buf, sizeof(buf)) == EN_CTRL_HEADER_SIZE);
    assert(en_ctrl_decode(buf, EN_CTRL_HEADER_SIZE, &out) == 0);
    assert(out.payload_len == 0 && out.opcode == EN_OP_GET_INFO);
}

static void test_ctrl_encode_rejects(void) {
    en_ctrl_msg_t in = {0};
    in.version = EN_CTRL_PROTOCOL_VERSION;
    in.payload_len = EN_CTRL_MAX_FRAME - EN_CTRL_HEADER_SIZE + 1; // one too many
    uint8_t buf[EN_CTRL_MAX_FRAME];
    assert(en_ctrl_encode(&in, buf, sizeof(buf)) == (size_t)-1);

    // Valid size but destination too small.
    in.payload_len = 20;
    uint8_t tiny[10];
    assert(en_ctrl_encode(&in, tiny, sizeof(tiny)) == (size_t)-1);
}

static void test_ctrl_decode_rejects(void) {
    en_ctrl_msg_t out;
    uint8_t buf[64];
    en_ctrl_msg_t m = {0};
    m.version = EN_CTRL_PROTOCOL_VERSION;
    m.opcode = EN_OP_MARK;
    m.payload_len = 10;
    size_t n = en_ctrl_encode(&m, buf, sizeof(buf));
    assert(n == EN_CTRL_HEADER_SIZE + 10);

    // Bad version.
    buf[0] = 2;
    assert(en_ctrl_decode(buf, n, &out) == -1);
    buf[0] = EN_CTRL_PROTOCOL_VERSION;

    // Truncated payload.
    assert(en_ctrl_decode(buf, EN_CTRL_HEADER_SIZE + 5, &out) == -1);
    // Shorter than a header.
    assert(en_ctrl_decode(buf, 4, &out) == -1);

    // A payload_len field larger than the frame cap.
    en_ctrl_msg_t bad = {0};
    bad.version = EN_CTRL_PROTOCOL_VERSION;
    bad.payload_len = EN_CTRL_MAX_FRAME; // > max payload (503)
    uint8_t big[EN_CTRL_MAX_FRAME];
    assert(en_ctrl_encode(&bad, big, sizeof(big)) == (size_t)-1);
}

static void test_opcode_validity(void) {
    assert(en_opcode_is_valid(0x01));
    assert(en_opcode_is_valid(0x10));
    assert(en_opcode_is_valid(0x14));
    assert(en_opcode_is_valid(0x22));
    assert(en_opcode_is_valid(0x42));
    assert(!en_opcode_is_valid(0x00));
    assert(!en_opcode_is_valid(0x0F));
    assert(!en_opcode_is_valid(0x15));
    assert(!en_opcode_is_valid(0x55));
}

int main(void) {
    test_uuid_derivation();
    test_ctrl_roundtrip();
    test_ctrl_empty_payload();
    test_ctrl_encode_rejects();
    test_ctrl_decode_rejects();
    test_opcode_validity();
    return 0;
}
