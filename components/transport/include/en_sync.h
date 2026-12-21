// components/transport/include/en_sync.h
// Resume-transfer block selection (design doc §6.3, §7.3, FR-07). Pure logic.
//
// The device records blocks with sequence 0..total-1. A phone ACK moves a
// contiguous durable watermark forward; blocks <= the watermark are confirmed
// persisted and safe to recycle. Between transfers the phone may also confirm
// individual blocks that sit ABOVE the watermark (a gap keeps the watermark from
// advancing). This tracker lets a resumed transfer skip those individually
// received blocks instead of re-sending them, while never requesting a block
// beyond what is actually recorded (total). It owns no flash or BLE state, so it
// is host-unit-testable.
#pragma once

#include <stddef.h>
#include <stdint.h>

// Width of the "confirmed above watermark" skip window, mirroring the 32-bit ACK
// bitmap the protocol carries (§7.3).
#define EN_SYNC_SKIP_WINDOW 32u

typedef struct {
    uint32_t durable;    // contiguous watermark, or EN_ACK_NONE when nothing yet
    uint32_t total;      // number of recorded blocks (valid seqs are 0..total-1)
    uint32_t skip_base;  // first seq the skip bitmap applies to
    uint32_t skip_bits;  // bit i set => seq skip_base+i already received above durable
} en_sync_t;

// Initialise for a stream with `total` recorded blocks and a known `durable`
// watermark (pass EN_ACK_NONE if nothing is confirmed yet).
void en_sync_init(en_sync_t *s, uint32_t total, uint32_t durable);

// Update the recorded block count as the session grows (new blocks appended).
void en_sync_set_total(en_sync_t *s, uint32_t total);

// Apply a new contiguous durable watermark. Resets the skip window to start
// above the new watermark. Never allowed to move backwards.
void en_sync_set_durable(en_sync_t *s, uint32_t durable);

// Record that a block strictly above the watermark was individually received.
// Blocks at/below the watermark or outside the skip window are ignored.
void en_sync_mark_received(en_sync_t *s, uint32_t seq);

// Fill out[] (capacity max_out) with the ascending block sequences that still
// need sending. Returns how many were written (a partial page means more remain).
size_t en_sync_pending(en_sync_t *s, uint32_t *out, size_t max_out);

// Lowest sequence still pending, or EN_ACK_NONE if everything recorded is done.
uint32_t en_sync_first_pending(en_sync_t *s);

// True when every recorded block is confirmed (nothing left to send).
int en_sync_complete(const en_sync_t *s);
