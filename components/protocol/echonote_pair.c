// components/protocol/echonote_pair.c
#include "echonote_pair.h"

#include <stdio.h>
#include <string.h>

static bool is_id_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_';
}

static bool valid_id(const char *s, size_t max_len) {
    size_t n = strlen(s);
    if (n == 0 || n > max_len) return false;
    for (size_t i = 0; i < n; i++) {
        if (!is_id_char(s[i])) return false;
    }
    return true;
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool decode_nonce(const char *src, size_t len, uint8_t *out) {
    if (len != EN_PAIR_NONCE_BYTES * 2u) return false;
    for (size_t i = 0; i < EN_PAIR_NONCE_BYTES; i++) {
        int hi = hex_nibble(src[i * 2]);
        int lo = hex_nibble(src[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

bool en_pair_build(const en_pair_offer_t *offer, char *dst, size_t dst_sz) {
    if (!offer || !dst || dst_sz == 0) return false;
    if (offer->version != 1) return false;
    if (!valid_id(offer->device_id, EN_PAIR_MAX_ID)) return false;
    if (!valid_id(offer->board, EN_PAIR_MAX_ID)) return false;

    char nonce_hex[EN_PAIR_NONCE_BYTES * 2 + 1];
    static const char H[] = "0123456789abcdef";
    for (size_t i = 0; i < EN_PAIR_NONCE_BYTES; i++) {
        nonce_hex[i * 2]     = H[(offer->nonce[i] >> 4) & 0xF];
        nonce_hex[i * 2 + 1] = H[offer->nonce[i] & 0xF];
    }
    nonce_hex[sizeof(nonce_hex) - 1] = '\0';

    int wrote = snprintf(dst, dst_sz,
                         "echonote://pair?v=1&device_id=%s&board=%s&nonce=%s",
                         offer->device_id, offer->board, nonce_hex);
    return wrote > 0 && (size_t)wrote < dst_sz;
}

// Extract a query parameter value into buf; returns false if absent/oversized.
static bool get_param(const char *qs, const char *key, char *buf, size_t buf_sz) {
    size_t klen = strlen(key);
    const char *p = qs;
    while ((p = strstr(p, key)) != NULL) {
        bool boundary = (p == qs || *(p - 1) == '&');
        if (boundary && p[klen] == '=') {
            const char *val = p + klen + 1;
            const char *end = strchr(val, '&');
            size_t vlen = end ? (size_t)(end - val) : strlen(val);
            if (vlen == 0 || vlen >= buf_sz) return false;
            memcpy(buf, val, vlen);
            buf[vlen] = '\0';
            return true;
        }
        p += klen;
    }
    return false;
}

bool en_pair_parse(const char *uri, en_pair_offer_t *offer) {
    if (!uri || !offer) return false;
    const char prefix[] = "echonote://pair?";
    if (strncmp(uri, prefix, sizeof(prefix) - 1) != 0) return false;
    const char *qs = uri + sizeof(prefix) - 1;
    if (strlen(uri) >= EN_PAIR_MAX_URI) return false; // oversized frame rejection

    memset(offer, 0, sizeof(*offer));

    char ver[8];
    if (!get_param(qs, "v", ver, sizeof(ver))) return false;
    if (ver[0] != '1' || ver[1] != '\0') return false; // only v=1 supported
    offer->version = 1;

    if (!get_param(qs, "device_id", offer->device_id, sizeof(offer->device_id))) return false;
    if (!valid_id(offer->device_id, EN_PAIR_MAX_ID)) return false;

    if (!get_param(qs, "board", offer->board, sizeof(offer->board))) return false;
    if (!valid_id(offer->board, EN_PAIR_MAX_ID)) return false;

    char nonce_hex[EN_PAIR_NONCE_BYTES * 2 + 1];
    if (!get_param(qs, "nonce", nonce_hex, sizeof(nonce_hex))) return false;
    if (!decode_nonce(nonce_hex, strlen(nonce_hex), offer->nonce)) return false;

    return true;
}

bool en_pair_is_live(uint32_t issued_s, uint32_t now_s, uint32_t ttl_s) {
    if (now_s < issued_s) return false;        // clock rewind / replay guard
    if (ttl_s == 0) ttl_s = EN_PAIR_DEFAULT_TTL_S;
    return (now_s - issued_s) < ttl_s;
}

bool en_pair_nonce_matches(const en_pair_offer_t *offer, const uint8_t *expected) {
    if (!offer || !expected) return false;
    return memcmp(offer->nonce, expected, EN_PAIR_NONCE_BYTES) == 0;
}
