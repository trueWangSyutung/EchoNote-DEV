// components/storage/echonote_ack.c
#include "echonote_ack.h"

// base is the highest contiguous seq the receiver asserts (or EN_ACK_NONE when
// it has proven nothing contiguous). bitmap bit i means block base+1+i was seen.
uint32_t en_ack_apply(en_ack_state_t *st, uint32_t ack_contiguous, uint32_t ack_bitmap) {
    if (!st) return EN_ACK_NONE;

    // "Nothing contiguous yet" carries no advancement info; the bitmap is only
    // meaningful relative to a real base. Never fabricate a watermark (§7.3).
    if (ack_contiguous == EN_ACK_NONE) return st->durable;

    uint32_t base = ack_contiguous;
    // Extend the contiguous run only while bitmap bits are unbroken (no gap jump).
    uint32_t candidate = base;
    for (int i = 0; i < 32; i++) {
        if (ack_bitmap & (1u << i)) {
            candidate = base + 1u + (uint32_t)i;
        } else {
            break;
        }
    }

    // Monotonic: never regress.
    if (st->durable != EN_ACK_NONE && candidate < st->durable) {
        return st->durable;
    }
    st->durable = candidate;
    return st->durable;
}

bool en_ack_covers(const en_ack_state_t *st, uint32_t seq) {
    if (!st || st->durable == EN_ACK_NONE) return false;
    return seq <= st->durable;
}
