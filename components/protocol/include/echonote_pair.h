// components/protocol/include/echonote_pair.h
// QR pairing payload (design doc §3). Pure logic, host-testable.
// Format: echonote://pair?v=1&device_id=DEVICE_ID&board=passport&nonce=<hex>
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EN_PAIR_NONCE_BYTES   16u   // 128 bit minimum (§3)
#define EN_PAIR_MAX_URI       160u  // bounded buffer for the on-screen QR
#define EN_PAIR_MAX_ID        40u
#define EN_PAIR_DEFAULT_TTL_S 120u  // QR validity window

typedef struct {
    char     device_id[EN_PAIR_MAX_ID + 1];
    char     board[EN_PAIR_MAX_ID + 1];
    uint8_t  nonce[EN_PAIR_NONCE_BYTES];
    uint8_t  version;
} en_pair_offer_t;

// Build the pairing URI into dst. nonce must be EN_PAIR_NONCE_BYTES long.
// Returns true on success. Rejects empty/oversized/invalid-charset fields.
bool en_pair_build(const en_pair_offer_t *offer, char *dst, size_t dst_sz);

// Parse a pairing URI into offer. Strict: scheme/version/charset/length/nonce-size
// are all validated; malformed or hostile input returns false.
bool en_pair_parse(const char *uri, en_pair_offer_t *offer);

// True while `now_s` is within [issued_s, issued_s + ttl_s). Guards against
// expired QRs and clock-rewind (now before issue).
bool en_pair_is_live(uint32_t issued_s, uint32_t now_s, uint32_t ttl_s);

// A nonce is only ever used once: compare against the stored challenge.
bool en_pair_nonce_matches(const en_pair_offer_t *offer, const uint8_t *expected);
