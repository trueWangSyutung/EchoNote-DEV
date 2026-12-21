// tests/test_echonote_pair.c — host test for QR pairing URI (§3).
#include <assert.h>
#include <string.h>

#include "echonote_pair.h"

static void fill(en_pair_offer_t *o) {
    memset(o, 0, sizeof(*o));
    o->version = 1;
    strcpy(o->device_id, "EN-A1B2-C3D4");
    strcpy(o->board, "passport");
    for (size_t i = 0; i < EN_PAIR_NONCE_BYTES; i++) o->nonce[i] = (uint8_t)(i + 0xA0);
}

static void test_build_parse_roundtrip(void) {
    en_pair_offer_t in; fill(&in);
    char uri[EN_PAIR_MAX_URI];
    assert(en_pair_build(&in, uri, sizeof(uri)));
    assert(strncmp(uri, "echonote://pair?", 16) == 0);
    en_pair_offer_t out;
    assert(en_pair_parse(uri, &out));
    assert(out.version == 1);
    assert(strcmp(out.device_id, in.device_id) == 0);
    assert(strcmp(out.board, in.board) == 0);
    assert(memcmp(out.nonce, in.nonce, EN_PAIR_NONCE_BYTES) == 0);
}

static void test_rejects_bad_scheme(void) {
    en_pair_offer_t out;
    assert(!en_pair_parse("http://pair?v=1&device_id=x&board=b&nonce=00", &out));
}

static void test_rejects_short_nonce(void) {
    en_pair_offer_t out;
    assert(!en_pair_parse(
        "echonote://pair?v=1&device_id=D1&board=passport&nonce=abcd", &out));
}

static void test_rejects_version_mismatch(void) {
    en_pair_offer_t out;
    assert(!en_pair_parse(
        "echonote://pair?v=2&device_id=D1&board=passport&nonce="
        "000102030405060708090a0b0c0d0e0f", &out));
}

static void test_rejects_injection_charset(void) {
    en_pair_offer_t in; fill(&in);
    strcpy(in.device_id, "bad&device=x"); // must not be buildable
    char uri[EN_PAIR_MAX_URI];
    assert(!en_pair_build(&in, uri, sizeof(uri)));
}

static void test_ttl(void) {
    assert(en_pair_is_live(1000, 1050, 120));
    assert(en_pair_is_live(1000, 1119, 120));
    assert(!en_pair_is_live(1000, 1120, 120)); // exactly at ttl boundary -> expired
    assert(!en_pair_is_live(1000, 999, 120));  // clock rewind rejected
}

int main(void) {
    test_build_parse_roundtrip();
    test_rejects_bad_scheme();
    test_rejects_short_nonce();
    test_rejects_version_mismatch();
    test_rejects_injection_charset();
    test_ttl();
    return 0;
}
