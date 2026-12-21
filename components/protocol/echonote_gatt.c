// components/protocol/echonote_gatt.c
#include "echonote_gatt.h"

#include <string.h>

const uint8_t EN_UUID_BASE128[16] = {
    0xA9, 0xE1, 0x00, 0x00, // first field (short number goes in bytes 2..3)
    0x6C, 0x42,             // 6c42
    0x4E, 0x1B,             // 4e1b
    0x9D, 0x23,             // 9d23
    0x53, 0xE6,             // 53e6
    0x00, 0x00, 0x00, 0x00  // last field
};

void en_uuid128_for(uint16_t short_num, uint8_t out[16]) {
    memcpy(out, EN_UUID_BASE128, 16);
    out[2] = (uint8_t)(short_num >> 8);
    out[3] = (uint8_t)(short_num & 0xFF);
}

static void put_u16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static uint16_t get_u16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

size_t en_ctrl_encode(const en_ctrl_msg_t *m, uint8_t *dst, size_t dst_sz) {
    if (!m || !dst) {
        return (size_t)-1;
    }
    if (m->payload_len > EN_CTRL_MAX_FRAME - EN_CTRL_HEADER_SIZE) {
        return (size_t)-1;
    }
    size_t total = EN_CTRL_HEADER_SIZE + m->payload_len;
    if (dst_sz < total) {
        return (size_t)-1;
    }
    dst[0] = m->version;
    put_u32(dst + 1, m->request_id);
    put_u16(dst + 5, m->opcode);
    put_u16(dst + 7, m->payload_len);
    if (m->payload_len) {
        memcpy(dst + EN_CTRL_HEADER_SIZE, m->payload, m->payload_len);
    }
    return total;
}

int en_ctrl_decode(const uint8_t *src, size_t src_len, en_ctrl_msg_t *out) {
    if (!src || !out || src_len < EN_CTRL_HEADER_SIZE) {
        return -1;
    }
    if (src[0] != EN_CTRL_PROTOCOL_VERSION) {
        return -1;
    }
    uint16_t plen = get_u16(src + 7);
    if (plen > EN_CTRL_MAX_FRAME - EN_CTRL_HEADER_SIZE) {
        return -1;
    }
    if (src_len < EN_CTRL_HEADER_SIZE + plen) {
        return -1; // truncated payload
    }
    out->version = src[0];
    out->request_id = get_u32(src + 1);
    out->opcode = get_u16(src + 5);
    out->payload_len = plen;
    if (plen) {
        memcpy(out->payload, src + EN_CTRL_HEADER_SIZE, plen);
    }
    return 0;
}

int en_opcode_is_valid(uint16_t opcode) {
    switch (opcode) {
        case EN_OP_GET_INFO:
        case EN_OP_SET_TIME:
        case EN_OP_START:
        case EN_OP_PAUSE:
        case EN_OP_RESUME:
        case EN_OP_STOP:
        case EN_OP_MARK:
        case EN_OP_LIST:
        case EN_OP_SYNC_OPEN:
        case EN_OP_DELETE:
        case EN_OP_WIFI_CONFIG:
        case EN_OP_OTA_CHECK:
        case EN_OP_OTA_START:
        case EN_OP_OTA_CANCEL:
            return 1;
        default:
            return 0;
    }
}
