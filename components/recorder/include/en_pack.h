// components/recorder/include/en_pack.h
// Packs a stream of Opus frames into storage blocks (design doc §6.2, §8).
// Pure logic: no LittleFS / ESP-IDF dependency, host-unit-testable.
//
// Block payload layout (matches echonote_block.h): for each frame a 16-bit
// little-endian length followed by that many Opus bytes. A frame is appended to
// the in-progress block; when it would overflow EN_BLK_PAYLOAD_MAX the previous
// block is flushed through the callback first. sample_offset advances by
// samples_per_frame for every frame so a receiver can place blocks on a timeline.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "echonote_block.h"

#define EN_PACK_SAMPLES_PER_FRAME 320u // 20 ms @ 16 kHz (design default)

// Invoked once per completed block. Return false to signal backpressure: the
// packer keeps the block buffered so the caller can retry later.
typedef bool (*en_pack_flush_fn)(const en_block_hdr_t *header, const uint8_t *payload,
                                 size_t payload_len, void *user);

typedef struct {
    uint32_t next_sequence;
    uint64_t block_start_sample; // sample offset of the first frame of the open block
    uint32_t samples_per_frame;
    uint16_t frame_count;        // frames currently buffered in the open block
    size_t   payload_len;        // bytes currently buffered
    uint8_t  payload[EN_BLK_PAYLOAD_MAX];
} en_pack_t;

// Start packing at the given sequence number and timeline sample offset.
void en_pack_init(en_pack_t *p, uint32_t start_sequence, uint64_t start_sample,
                  uint32_t samples_per_frame);

// Append one Opus frame. A frame larger than a whole block payload (plus its
// 2-byte length prefix) can never be stored and yields -1. Returns:
//   0  = frame buffered (a prior block may have been flushed first)
//  -1  = invalid argument / oversized frame (block state unchanged)
//  -2  = flush backpressure; the frame was NOT added, retry later
int en_pack_add_frame(en_pack_t *p, const uint8_t *data, uint16_t len,
                      en_pack_flush_fn cb, void *user);

// Flush any buffered frames as a final (possibly partial) block. No-op when the
// block is empty. Returns 0, or -2 if the callback applied backpressure.
int en_pack_flush(en_pack_t *p, en_pack_flush_fn cb, void *user);

// Bytes/frames currently buffered without an external flush.
size_t en_pack_pending_bytes(const en_pack_t *p);
uint16_t en_pack_pending_frames(const en_pack_t *p);
