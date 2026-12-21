// components/protocol/include/echonote_gatt.h
// EchoNote GATT contract + control-frame codec (design doc §7.2, §7.4). Pure.
//
// This header is the SINGLE SOURCE OF TRUTH for the agreed BLE interface so the
// NimBLE wiring and the phone cannot silently drift apart:
//   * 128-bit UUID base and the short-number derivation rule from §7.2.
//   * Service / characteristic short numbers and the §7.4 opcode values.
//   * Negotiation targets and control-frame limits.
// The control frame uses the "fixed TLV" variant the doc permits for v1 (a
// frozen encoding, not a placeholder): ver u8 | request_id u32 | opcode u16 |
// payload_len u16 (all little-endian) | payload, total capped at 512 B.
#pragma once

#include <stddef.h>
#include <stdint.h>

// --- UUID base (design doc §7.2): a9e10000-6c42-4e1b-9d23-53e600000000 ------
// Stored in canonical big-endian byte order (text order). The first field's low
// 16 bits are replaced by a 4-digit short number to form each entity UUID.
extern const uint8_t EN_UUID_BASE128[16];

// Fill out[16] with the base but with bytes[2..3] = short (big-endian), matching
// the §7.2 "replace the last four hex digits of the first field" rule.
void en_uuid128_for(uint16_t short_num, uint8_t out[16]);

// --- Service / characteristic short numbers (design doc §7.2) ---------------
#define EN_SVC_DEVICE   0x0001u
#define EN_CHAR_DEV_INFO 0x0101u // Read
#define EN_CHAR_DEV_STAT 0x0102u // Read/Notify
#define EN_SVC_CONTROL  0x0002u
#define EN_CHAR_CTRL_CMD 0x0201u // Write with response
#define EN_CHAR_CTRL_RES 0x0202u // Indicate
#define EN_SVC_AUDIO    0x0003u
#define EN_CHAR_AUDIO_DAT 0x0301u // Notify
#define EN_CHAR_AUDIO_ACK 0x0302u // Write with response
#define EN_SVC_AI       0x0004u
#define EN_CHAR_AI_TRANSCRIPT 0x0401u // Write with response
#define EN_SVC_OTA      0x0005u
#define EN_CHAR_OTA_CTRL 0x0501u // Write with response
#define EN_CHAR_OTA_STAT 0x0502u // Read/Notify

// --- Negotiation targets (§7.2) and control-plane limits -------------------
#define EN_GATT_REQ_MTU        247u
#define EN_GATT_REQ_DLE        251u
#define EN_CTRL_PROTOCOL_VERSION 1u
#define EN_CTRL_MAX_FRAME      512u
#define EN_CTRL_HEADER_SIZE      9u // 1 + 4 + 2 + 2
#define EN_SYNC_SEND_WINDOW      4u
#define EN_ACK_TIMEOUT_MS     3000u

// --- Control opcodes (§7.4) -------------------------------------------------
typedef enum {
    EN_OP_GET_INFO    = 0x01,
    EN_OP_SET_TIME    = 0x02,
    EN_OP_START       = 0x10,
    EN_OP_PAUSE       = 0x11,
    EN_OP_RESUME      = 0x12,
    EN_OP_STOP        = 0x13,
    EN_OP_MARK        = 0x14,
    EN_OP_LIST        = 0x20,
    EN_OP_SYNC_OPEN   = 0x21,
    EN_OP_DELETE      = 0x22,
    EN_OP_WIFI_CONFIG = 0x30,
    EN_OP_OTA_CHECK   = 0x40,
    EN_OP_OTA_START   = 0x41,
    EN_OP_OTA_CANCEL  = 0x42,
} en_opcode_t;

typedef struct {
    uint8_t  version;
    uint32_t request_id;
    uint16_t opcode;
    uint16_t payload_len;      // <= EN_CTRL_MAX_FRAME - EN_CTRL_HEADER_SIZE
    uint8_t  payload[EN_CTRL_MAX_FRAME - EN_CTRL_HEADER_SIZE];
} en_ctrl_msg_t;

// Serialize a control frame into dst. Returns bytes written, or (size_t)-1 if it
// would overflow dst_sz or the declared payload exceeds the frame cap.
size_t en_ctrl_encode(const en_ctrl_msg_t *m, uint8_t *dst, size_t dst_sz);

// Parse a control frame. Returns 0 on success, -1 on malformed input. Does not
// copy more than EN_CTRL_MAX_FRAME. Rejects wrong version, short reads, and a
// payload_len that overruns the buffer.
int en_ctrl_decode(const uint8_t *src, size_t src_len, en_ctrl_msg_t *out);

// True if opcode is one of the §7.4 defined commands.
int en_opcode_is_valid(uint16_t opcode);
