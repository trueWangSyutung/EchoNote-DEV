// components/transport/en_sync.c
#include "en_sync.h"

#include "echonote_ack.h" // EN_ACK_NONE

static uint32_t first_unacked(const en_sync_t *s) {
    return (s->durable == EN_ACK_NONE) ? 0u : (s->durable + 1u);
}

static void reset_skip(en_sync_t *s) {
    s->skip_base = first_unacked(s);
    s->skip_bits = 0;
}

void en_sync_init(en_sync_t *s, uint32_t total, uint32_t durable) {
    s->total = total;
    s->durable = durable;
    reset_skip(s);
}

void en_sync_set_total(en_sync_t *s, uint32_t total) {
    s->total = total;
}

void en_sync_set_durable(en_sync_t *s, uint32_t durable) {
    if (durable == EN_ACK_NONE) {
        return; // "nothing contiguous" must never erase a known watermark
    }
    if (s->durable != EN_ACK_NONE && durable < s->durable) {
        return; // monotonic only
    }
    s->durable = durable;
    reset_skip(s);
}

void en_sync_mark_received(en_sync_t *s, uint32_t seq) {
    if (seq < s->skip_base || seq >= s->skip_base + EN_SYNC_SKIP_WINDOW) {
        return;
    }
    s->skip_bits |= 1u << (seq - s->skip_base);
}

size_t en_sync_pending(en_sync_t *s, uint32_t *out, size_t max_out) {
    size_t n = 0;
    for (uint32_t seq = first_unacked(s); seq < s->total && n < max_out; seq++) {
        if (seq >= s->skip_base && seq < s->skip_base + EN_SYNC_SKIP_WINDOW &&
            (s->skip_bits & (1u << (seq - s->skip_base)))) {
            continue;
        }
        out[n++] = seq;
    }
    return n;
}

uint32_t en_sync_first_pending(en_sync_t *s) {
    uint32_t one;
    return en_sync_pending(s, &one, 1) == 1 ? one : EN_ACK_NONE;
}

int en_sync_complete(const en_sync_t *s) {
    for (uint32_t seq = first_unacked(s); seq < s->total; seq++) {
        if (seq >= s->skip_base && seq < s->skip_base + EN_SYNC_SKIP_WINDOW &&
            (s->skip_bits & (1u << (seq - s->skip_base)))) {
            continue;
        }
        return 0; // found a not-yet-received block
    }
    return 1;
}
