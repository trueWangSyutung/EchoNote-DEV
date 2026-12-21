// tests/test_echonote_markers.c — host test for the important-moment timeline.
#include <assert.h>

#include "en_markers.h"

static void test_monotonic_and_count(void) {
    en_marker_set_t s;
    en_marker_init(&s, 16000); // 1 s @ 16 kHz
    assert(en_marker_count(&s) == 0);
    assert(en_marker_add(&s, 16000, EN_MARKER_KIND_MARK) == 0);
    assert(en_marker_add(&s, 40000, EN_MARKER_KIND_MARK) == 1);
    assert(en_marker_add(&s, 100000, EN_MARKER_KIND_MARK) == 2);
    assert(en_marker_count(&s) == 3);
    assert(en_marker_at(&s, 0)->sample == 16000);
    assert(en_marker_at(&s, 2)->sample == 100000);
    assert(en_marker_at(&s, 3) == NULL); // out of range
}

static void test_coalesce_within_gap(void) {
    en_marker_set_t s;
    en_marker_init(&s, 16000);
    assert(en_marker_add(&s, 100000, EN_MARKER_KIND_MARK) == 0);
    assert(en_marker_add(&s, 100000, EN_MARKER_KIND_MARK) == -1); // equal -> coalesced
    assert(en_marker_add(&s, 110000, EN_MARKER_KIND_MARK) == -1); // gap 10000 < 16000
    assert(en_marker_add(&s, 115999, EN_MARKER_KIND_MARK) == -1); // just under
    assert(en_marker_add(&s, 116000, EN_MARKER_KIND_MARK) == 1);  // exactly the gap -> ok
    assert(en_marker_count(&s) == 2);
}

static void test_reject_non_monotonic(void) {
    en_marker_set_t s;
    en_marker_init(&s, 0); // no debounce, but must still be strictly increasing
    assert(en_marker_add(&s, 500, EN_MARKER_KIND_MARK) == 0);
    assert(en_marker_add(&s, 400, EN_MARKER_KIND_MARK) == -1); // backwards
    assert(en_marker_count(&s) == 1);
}

static void test_full(void) {
    en_marker_set_t s;
    en_marker_init(&s, 1);
    for (size_t i = 0; i < EN_MARKER_MAX; i++) {
        assert(en_marker_add(&s, (uint64_t)i * 10 + 10, EN_MARKER_KIND_MARK) == (int)i);
    }
    assert(en_marker_count(&s) == EN_MARKER_MAX);
    assert(en_marker_add(&s, (uint64_t)EN_MARKER_MAX * 10 + 100, EN_MARKER_KIND_MARK) == -2);
    en_marker_clear(&s);
    assert(en_marker_count(&s) == 0);
    // After clear we can add again from a fresh low sample.
    assert(en_marker_add(&s, 5, EN_MARKER_KIND_MARK) == 0);
}

static void test_sample_to_ms(void) {
    assert(en_sample_to_ms(0, 16000) == 0);
    assert(en_sample_to_ms(16000, 16000) == 1000);
    assert(en_sample_to_ms(8000, 16000) == 500);
    assert(en_sample_to_ms(320, 16000) == 20); // one 20 ms Opus frame
    assert(en_sample_to_ms(48000, 0) == 0);    // guard against div-by-zero
    // Long session: 60 minutes @ 16 kHz = 57,600,000 samples -> 3,600,000 ms.
    assert(en_sample_to_ms(57600000ull, 16000) == 3600000ull);
}

int main(void) {
    test_monotonic_and_count();
    test_coalesce_within_gap();
    test_reject_non_monotonic();
    test_full();
    test_sample_to_ms();
    return 0;
}
