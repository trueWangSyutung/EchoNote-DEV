// components/protocol/include/echonote_frame.h
// EchoNote BLE audio-block fragmentation (design doc §7.3).
// Pure logic: no ESP-IDF / NimBLE dependency so it is host-unit-testable.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EN_FRAME_VERSION       1u
#define EN_FRAG_FLAG_START     0x01u
#define EN_FRAG_FLAG_END       0x02u
#define EN_FRAG_FLAG_RETRY     0x04u

// 12-byte fragment header, little-endian on the wire.
#define EN_FRAG_HEADER_SIZE    12u
// Hard ceiling for one serialized audio block on the wire (design doc §7.3).
#define EN_BLOCK_MAX_BYTES     4608u
// ATT header consumes 3 bytes; MTU 247 => 232-byte payload ceiling.
#define EN_ATT_HEADER_SIZE     3u
// ACK "no contiguous confirmation yet" sentinel (must not be read as a real seq).
#define EN_ACK_NOT_CONFIRMED   0xFFFFFFFFu

typedef struct {
    uint8_t  version;
    uint8_t  flags;
    uint16_t stream_id;
    uint32_t block_seq;
    uint16_t fragment_offset;
    uint16_t total_len;
} en_frag_header_t;

// Largest audio payload a single ATT notification carries for a negotiated MTU.
// Returns 0 when the MTU is too small to carry even the header.
size_t en_frag_max_payload(uint16_t att_mtu);

// Encode a header into exactly EN_FRAG_HEADER_SIZE bytes. Returns bytes written
// (always EN_FRAG_HEADER_SIZE) or 0 if dst is null.
size_t en_frag_header_encode(const en_frag_header_t *h, uint8_t *dst);

// Parse EN_FRAG_HEADER_SIZE bytes into a header. Validates version and that the
// offset+len never exceed EN_BLOCK_MAX_BYTES. Returns false on malformed input.
bool en_frag_header_decode(const uint8_t *src, size_t src_len, en_frag_header_t *out);

// Callback invoked once per fragment, in offset order. Return false from cb to
// abort the walk (e.g. send queue full). total_bytes must be <= EN_BLOCK_MAX_BYTES.
typedef bool (*en_frag_emit_fn)(const en_frag_header_t *header,
                                const uint8_t *payload, size_t payload_len,
                                void *user);

// Split a serialized block into MTU-sized fragments and emit each. START/END
// flags are set automatically. Returns number of fragments emitted, or
// (size_t)-1 on invalid arguments.
size_t en_frag_emit_block(uint16_t stream_id, uint32_t block_seq, uint16_t att_mtu,
                          const uint8_t *block, size_t block_len, bool is_retry,
                          en_frag_emit_fn cb, void *user);

// ---- Reassembly ----
// Tracks byte coverage for one incoming block. Caller zeroes the struct before
// first use. Coverage bitmap is 1 byte per 8 bytes of block, sized for the cap.
#define EN_REASM_WORDS (EN_BLOCK_MAX_BYTES / 64u + 1u)
typedef struct {
    uint32_t block_seq;
    uint16_t total_len;      // 0 until a header declares the real length
    uint16_t received;       // bytes covered so far
    bool     saw_start;
    bool     saw_end;
    uint64_t coverage[EN_REASM_WORDS]; // bit i = byte i received
} en_reasm_t;

// Feed one decoded fragment. Payload bytes must have been already copied by the
// caller into a contiguous staging buffer at the header's offset; this updates
// bookkeeping and validates flags/consistency. Returns:
//   0 = accepted, block still incomplete
//   1 = accepted and block now fully covered (complete)
//  -1 = rejected (malformed, out of range, inconsistent total_len/offset)
int en_reasm_feed(en_reasm_t *r, const en_frag_header_t *h, size_t payload_len);

// True if every byte in [0, total_len) has been covered and an END was seen.
bool en_reasm_is_complete(const en_reasm_t *r);
