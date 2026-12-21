// components/storage/include/echonote_block.h
// Serialized audio-block record for LittleFS (design doc §6.2). Pure logic.
//
// Wire layout, all integers little-endian:
//   fixed header (26 B): magic[4]="ENBK" | version u8 | flags u8 |
//                        sequence u32 | sample_offset u64 | frame_count u16 |
//                        payload_len u16 | header_crc32 u32
//   payload (payload_len B): per-frame u16 length + Opus bytes
//   integrity (4 or 16 B): CRC32 if plain, AES-GCM tag if encrypted (flags bit)
//   commit_magic u32: written last, only present when the block is complete
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EN_BLK_MAGIC        0x424B4E45u // "ENBK" little-endian bytes E N B K
#define EN_BLK_COMMIT       0xC0FFEEDDu  // trailing "fully written" marker
#define EN_BLK_VERSION      1u
#define EN_BLK_FLAG_ENCRYPTED 0x01u      // integrity field is a 16-byte GCM tag
#define EN_BLK_PAYLOAD_MAX  4096u
#define EN_BLK_HEADER_SIZE  26u

typedef struct {
    uint32_t sequence;
    uint64_t sample_offset;
    uint16_t frame_count;
    uint16_t payload_len;   // <= EN_BLK_PAYLOAD_MAX
    uint8_t  version;
    uint8_t  flags;
} en_block_hdr_t;

// CRC32 length for the integrity field given flags.
size_t en_block_integrity_len(uint8_t flags);

// Serialize header+payload+integrity (WITHOUT commit tail) into dst.
// Returns total bytes written, or (size_t)-1 if dst_sz too small / payload oversized.
size_t en_block_serialize(const en_block_hdr_t *h, const uint8_t *payload,
                          const uint8_t *integrity, uint8_t *dst, size_t dst_sz);

// Parse+validate a stored block (header+payload, integrity optional, commit
// checked when present). On false, nothing is written to *h. commit_ok reports
// whether a valid trailing commit marker was found (a torn tail has none).
bool en_block_parse(const uint8_t *src, size_t src_len, en_block_hdr_t *h,
                    bool *commit_ok);
