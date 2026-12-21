// components/protocol/echonote_frame.c
#include "echonote_frame.h"
#include <string.h>

static uint16_t rd_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void wr_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)(v >> 8);
}
static void wr_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF); p[3] = (uint8_t)((v >> 24) & 0xFF);
}

size_t en_frag_max_payload(uint16_t att_mtu) {
    if (att_mtu <= EN_ATT_HEADER_SIZE + EN_FRAG_HEADER_SIZE) {
        return 0;
    }
    return (size_t)(att_mtu - EN_ATT_HEADER_SIZE - EN_FRAG_HEADER_SIZE);
}

size_t en_frag_header_encode(const en_frag_header_t *h, uint8_t *dst) {
    if (!h || !dst) return 0;
    dst[0] = h->version;
    dst[1] = h->flags;
    wr_le16(dst + 2, h->stream_id);
    wr_le32(dst + 4, h->block_seq);
    wr_le16(dst + 8, h->fragment_offset);
    wr_le16(dst + 10, h->total_len);
    return EN_FRAG_HEADER_SIZE;
}

bool en_frag_header_decode(const uint8_t *src, size_t src_len, en_frag_header_t *out) {
    if (!src || !out || src_len < EN_FRAG_HEADER_SIZE) return false;
    if (src[0] != EN_FRAME_VERSION) return false;

    en_frag_header_t h;
    h.version         = src[0];
    h.flags           = (uint8_t)(src[1] & 0x07u); // only START/END/RETRY defined
    h.stream_id       = rd_le16(src + 2);
    h.block_seq       = rd_le32(src + 4);
    h.fragment_offset = rd_le16(src + 8);
    h.total_len       = rd_le16(src + 10);

    // total_len must fit the block cap, and offset must not run past it.
    if (h.total_len > EN_BLOCK_MAX_BYTES) return false;
    if ((uint32_t)h.fragment_offset + (uint32_t)(src_len - EN_FRAG_HEADER_SIZE) >
        EN_BLOCK_MAX_BYTES) {
        return false;
    }
    if (h.fragment_offset > h.total_len) return false;

    *out = h;
    return true;
}

size_t en_frag_emit_block(uint16_t stream_id, uint32_t block_seq, uint16_t att_mtu,
                          const uint8_t *block, size_t block_len, bool is_retry,
                          en_frag_emit_fn cb, void *user) {
    if (!block || !cb) return (size_t)-1;
    if (block_len == 0 || block_len > EN_BLOCK_MAX_BYTES) return (size_t)-1;
    size_t cap = en_frag_max_payload(att_mtu);
    if (cap == 0) return (size_t)-1;
    if (block_len > UINT16_MAX) return (size_t)-1; // total_len field is u16

    size_t emitted = 0;
    size_t offset = 0;
    while (offset < block_len) {
        size_t chunk = block_len - offset;
        if (chunk > cap) chunk = cap;

        en_frag_header_t h = {
            .version         = EN_FRAME_VERSION,
            .flags           = is_retry ? EN_FRAG_FLAG_RETRY : 0u,
            .stream_id       = stream_id,
            .block_seq       = block_seq,
            .fragment_offset = (uint16_t)offset,
            .total_len       = (uint16_t)block_len,
        };
        if (offset == 0) h.flags |= EN_FRAG_FLAG_START;
        if (offset + chunk >= block_len) h.flags |= EN_FRAG_FLAG_END;

        if (!cb(&h, block + offset, chunk, user)) {
            return emitted; // caller aborted the walk
        }
        emitted++;
        offset += chunk;
    }
    return emitted;
}

static void set_bits(uint64_t *words, size_t bit_start, size_t count) {
    for (size_t i = 0; i < count; i++) {
        size_t bit = bit_start + i;
        words[bit / 64u] |= (uint64_t)1u << (bit % 64u);
    }
}

static bool bit_is_set(const uint64_t *words, size_t bit) {
    return (words[bit / 64u] >> (bit % 64u)) & 1u;
}

int en_reasm_feed(en_reasm_t *r, const en_frag_header_t *h, size_t payload_len) {
    if (!r || !h) return -1;
    if (h->version != EN_FRAME_VERSION) return -1;
    if (h->total_len == 0 || h->total_len > EN_BLOCK_MAX_BYTES) return -1;

    // Consistency across a single block reassembly.
    if (r->total_len != 0 && r->total_len != h->total_len) return -1;
    if (r->block_seq != 0 && (r->received != 0) && r->block_seq != h->block_seq) return -1;

    if (payload_len == 0) return -1;
    uint32_t end = (uint32_t)h->fragment_offset + (uint32_t)payload_len;
    if (end > h->total_len) return -1; // oversized: "不允许超长重组"

    if (h->flags & EN_FRAG_FLAG_START) {
        if (h->fragment_offset != 0) return -1; // START must begin at offset 0
        r->saw_start = true;
    }
    if (h->flags & EN_FRAG_FLAG_END) {
        if (end != h->total_len) return -1; // END must reach the declared length
        r->saw_end = true;
    }

    r->block_seq = h->block_seq;
    r->total_len = h->total_len;
    set_bits(r->coverage, h->fragment_offset, payload_len);

    // Recompute covered byte count.
    uint16_t covered = 0;
    for (uint16_t i = 0; i < r->total_len; i++) {
        if (bit_is_set(r->coverage, i)) covered++;
    }
    r->received = covered;

    if (en_reasm_is_complete(r)) return 1;
    return 0;
}

bool en_reasm_is_complete(const en_reasm_t *r) {
    if (!r || r->total_len == 0 || !r->saw_start || !r->saw_end) return false;
    if (r->received != r->total_len) return false;
    for (uint16_t i = 0; i < r->total_len; i++) {
        if (!bit_is_set(r->coverage, i)) return false;
    }
    return true;
}
