// tests/test_echonote_sync.c — host test for resume-transfer block selection.
#include <assert.h>
#include <string.h>

#include "en_sync.h"
#include "echonote_ack.h" // EN_ACK_NONE

static size_t collect_all(en_sync_t *s, uint32_t *out, size_t cap) {
    return en_sync_pending(s, out, cap);
}

static void test_none_confirmed_sends_all(void) {
    en_sync_t s;
    uint32_t out[16];
    en_sync_init(&s, 10, EN_ACK_NONE);
    assert(en_sync_first_pending(&s) == 0);
    assert(collect_all(&s, out, 16) == 10);
    for (uint32_t i = 0; i < 10; i++) assert(out[i] == i);
    assert(!en_sync_complete(&s));
}

static void test_watermark_skips_below(void) {
    en_sync_t s;
    uint32_t out[16];
    en_sync_init(&s, 10, 2); // blocks 0..2 confirmed
    assert(collect_all(&s, out, 16) == 7);
    assert(out[0] == 3 && out[6] == 9);
    assert(en_sync_first_pending(&s) == 3);
}

static void test_mark_received_skips_above_gap(void) {
    en_sync_t s;
    uint32_t out[16];
    en_sync_init(&s, 10, 2); // pending 3..9
    en_sync_mark_received(&s, 5);
    en_sync_mark_received(&s, 7);
    assert(collect_all(&s, out, 16) == 5); // {3,4,6,8,9}
    assert(out[0] == 3 && out[1] == 4 && out[2] == 6 && out[3] == 8 && out[4] == 9);
}

static void test_mark_at_or_below_watermark_ignored(void) {
    en_sync_t s;
    en_sync_init(&s, 10, 4); // pending 5..9
    en_sync_mark_received(&s, 4); // at/below watermark: no effect
    en_sync_mark_received(&s, 2);
    uint32_t out[16];
    assert(collect_all(&s, out, 16) == 5); // still 5..9
    assert(out[0] == 5);
}

static void test_window_boundary(void) {
    en_sync_t s;
    en_sync_init(&s, EN_SYNC_SKIP_WINDOW + 60, 0); // pending 1..
    // Inside the window (seq skip_base..skip_base+31): 1 + (32-1) = 32 range from base1.
    en_sync_mark_received(&s, 20); // inside
    // Outside the window: base=1, window covers 1..32; seq 40 is beyond -> ignored.
    en_sync_mark_received(&s, 40);
    uint32_t out[128];
    size_t n = collect_all(&s, out, 128);
    // total 92, seqs 1..91 pending except 20 (skipped) and 40 (still pending) => 90 pending.
    assert(n == 90);
    // Verify 40 present, 20 absent.
    int has20 = 0, has40 = 0;
    for (size_t i = 0; i < n; i++) { if (out[i] == 20) has20 = 1; if (out[i] == 40) has40 = 1; }
    assert(!has20);
    assert(has40);
}

static void test_durable_advance_resets_skip(void) {
    en_sync_t s;
    en_sync_init(&s, 10, 2);
    en_sync_mark_received(&s, 5);
    en_sync_set_durable(&s, 6); // now 0..6 confirmed; skip bits from before reset
    uint32_t out[16];
    assert(collect_all(&s, out, 16) == 3); // 7,8,9
    assert(out[0] == 7);
    // Backwards watermark ignored (monotonic).
    en_sync_set_durable(&s, 1);
    assert(s.durable == 6);
    // NONE never erases a real watermark.
    en_sync_set_durable(&s, EN_ACK_NONE);
    assert(s.durable == 6);
}

static void test_total_growth_and_complete(void) {
    en_sync_t s;
    en_sync_init(&s, 0, EN_ACK_NONE);
    uint32_t out[4];
    assert(collect_all(&s, out, 4) == 0);
    assert(en_sync_complete(&s)); // nothing recorded => nothing pending
    en_sync_set_total(&s, 3);     // session appended 3 blocks
    assert(!en_sync_complete(&s));
    assert(collect_all(&s, out, 4) == 3);
    en_sync_set_durable(&s, 2);   // all three confirmed
    assert(en_sync_complete(&s));
    assert(en_sync_first_pending(&s) == EN_ACK_NONE);
}

static void test_pagination(void) {
    en_sync_t s;
    en_sync_init(&s, 100, EN_ACK_NONE);
    uint32_t page[10];
    // Pull the first 10, then simulate confirming them, pull next 10.
    assert(en_sync_pending(&s, page, 10) == 10);
    assert(page[0] == 0 && page[9] == 9);
    en_sync_set_durable(&s, 9);
    assert(en_sync_pending(&s, page, 10) == 10);
    assert(page[0] == 10 && page[9] == 19);
}

int main(void) {
    test_none_confirmed_sends_all();
    test_watermark_skips_below();
    test_mark_received_skips_above_gap();
    test_mark_at_or_below_watermark_ignored();
    test_window_boundary();
    test_durable_advance_resets_skip();
    test_total_growth_and_complete();
    test_pagination();
    return 0;
}
