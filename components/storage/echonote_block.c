// components/storage/echonote_block.c
#include "echonote_block.h"
#include "echonote_crc.h"
#include <string.h>

static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void wr64(uint8_t *p, uint64_t v) {
    wr32(p, (uint32_t)v); wr32(p + 4, (uint32_t)(v >> 32));
}
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p) {
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

size_t en_block_integrity_len(uint8_t flags) {
    return (flags & EN_BLK_FLAG_ENCRYPTED) ? 16u : 4u;
}

size_t en_block_serialize(const en_block_hdr_t *h, const uint8_t *payload,
                          const uint8_t *integrity, uint8_t *dst, size_t dst_sz) {
    if (!h || !dst) return (size_t)-1;
    if (h->payload_len > EN_BLK_PAYLOAD_MAX) return (size_t)-1;
    if (h->payload_len > 0 && !payload) return (size_t)-1;

    size_t ilen = en_block_integrity_len(h->flags);
    if (h->payload_len > 0 && (h->flags & EN_BLK_FLAG_ENCRYPTED) == 0 && !integrity) {
        return (size_t)-1; // plain blocks must carry a CRC
    }
    size_t total = EN_BLK_HEADER_SIZE + h->payload_len + ilen;
    if (dst_sz < total) return (size_t)-1;

    // Header fields, crc zeroed first.
    wr32(dst + 0, EN_BLK_MAGIC);
    dst[4] = h->version;
    dst[5] = h->flags;
    wr32(dst + 6, h->sequence);
    wr64(dst + 10, h->sample_offset);
    wr16(dst + 18, h->frame_count);
    wr16(dst + 20, h->payload_len);
    wr32(dst + 22, 0);
    uint32_t hcrc = en_crc32(dst, 22);
    wr32(dst + 22, hcrc);

    if (h->payload_len) memcpy(dst + EN_BLK_HEADER_SIZE, payload, h->payload_len);
    if (integrity) memcpy(dst + EN_BLK_HEADER_SIZE + h->payload_len, integrity, ilen);
    return total;
}

bool en_block_parse(const uint8_t *src, size_t src_len, en_block_hdr_t *h, bool *commit_ok) {
    if (!src || !h) return false;
    if (src_len < EN_BLK_HEADER_SIZE) return false;
    if (rd32(src + 0) != EN_BLK_MAGIC) return false;
    if (src[4] != EN_BLK_VERSION) return false;

    uint16_t payload_len = rd16(src + 20);
    if (payload_len > EN_BLK_PAYLOAD_MAX) return false;

    uint8_t flags = src[5];
    size_t ilen = en_block_integrity_len(flags);
    size_t core = EN_BLK_HEADER_SIZE + payload_len + ilen;
    if (src_len < core) return false; // cannot even hold declared body

    // Validate header self-check.
    uint32_t stored = rd32(src + 22);
    uint8_t tmp[EN_BLK_HEADER_SIZE];
    memcpy(tmp, src, EN_BLK_HEADER_SIZE);
    wr32(tmp + 22, 0);
    if (en_crc32(tmp, 22) != stored) return false;

    h->version = src[4];
    h->flags = flags;
    h->sequence = rd32(src + 6);
    h->sample_offset = rd64(src + 10);
    h->frame_count = rd16(src + 18);
    h->payload_len = payload_len;

    if (commit_ok) {
        *commit_ok = (src_len >= core + 4) && (rd32(src + core) == EN_BLK_COMMIT);
    }
    return true;
}
