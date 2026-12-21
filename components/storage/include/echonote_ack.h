// components/storage/include/echonote_ack.h
// Durable ACK watermark advancement (design doc §6.3, §7.3). Pure logic.
//
// A phone ACK carries: highest contiguous confirmed block_seq (or
// EN_ACK_NOT_CONFIRMED == 0xFFFFFFFF meaning "nothing contiguous yet") plus a
// 32-bit bitmap of individually received blocks at base+1 .. base+32. The device
// may only recycle blocks <= the durable watermark, so we must never let a stray
// high bit jump past a gap.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define EN_ACK_NONE 0xFFFFFFFFu

typedef struct {
    uint32_t durable; // highest block_seq proven persisted by receiver; EN_ACK_NONE -> 0
} en_ack_state_t;

// Apply an ACK. ack_contiguous/ack_bitmap are as received. Returns the new
// durable watermark. Monotonic: never moves backwards, never crosses a gap.
uint32_t en_ack_apply(en_ack_state_t *st, uint32_t ack_contiguous, uint32_t ack_bitmap);

// True if blocks [0, seq] are all considered durable (safe to recycle).
bool en_ack_covers(const en_ack_state_t *st, uint32_t seq);
