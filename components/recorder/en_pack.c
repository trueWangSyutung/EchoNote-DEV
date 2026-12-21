// components/recorder/en_pack.c
#include "en_pack.h"

#include <string.h>

void en_pack_init(en_pack_t *p, uint32_t start_sequence, uint64_t start_sample,
                  uint32_t samples_per_frame) {
    memset(p, 0, sizeof(*p));
    p->next_sequence = start_sequence;
    p->block_start_sample = start_sample;
    p->samples_per_frame = samples_per_frame ? samples_per_frame : EN_PACK_SAMPLES_PER_FRAME;
}

static int flush_locked(en_pack_t *p, en_pack_flush_fn cb, void *user) {
    if (p->frame_count == 0) {
        return 0;
    }
    en_block_hdr_t h = {
        .sequence = p->next_sequence,
        .sample_offset = p->block_start_sample,
        .frame_count = p->frame_count,
        .payload_len = (uint16_t)p->payload_len,
        .version = EN_BLK_VERSION,
        .flags = 0,
    };
    if (!cb(&h, p->payload, p->payload_len, user)) {
        return -2; // caller must retry; block state is left intact
    }
    p->block_start_sample += (uint64_t)p->frame_count * p->samples_per_frame;
    p->next_sequence++;
    p->payload_len = 0;
    p->frame_count = 0;
    return 0;
}

int en_pack_add_frame(en_pack_t *p, const uint8_t *data, uint16_t len,
                      en_pack_flush_fn cb, void *user) {
    if (!p || !data) {
        return -1;
    }
    size_t need = 2u + (size_t)len;
    if (need > EN_BLK_PAYLOAD_MAX) {
        return -1; // cannot ever fit one block
    }
    if (p->payload_len + need > EN_BLK_PAYLOAD_MAX) {
        int rc = flush_locked(p, cb, user);
        if (rc != 0) {
            return rc; // -2 backpressure: frame not added yet
        }
    }
    p->payload[p->payload_len++] = (uint8_t)(len & 0xFF);
    p->payload[p->payload_len++] = (uint8_t)((len >> 8) & 0xFF);
    memcpy(p->payload + p->payload_len, data, len);
    p->payload_len += len;
    p->frame_count++;
    return 0;
}

int en_pack_flush(en_pack_t *p, en_pack_flush_fn cb, void *user) {
    return flush_locked(p, cb, user);
}

size_t en_pack_pending_bytes(const en_pack_t *p) {
    return p->payload_len;
}

uint16_t en_pack_pending_frames(const en_pack_t *p) {
    return p->frame_count;
}
