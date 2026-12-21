// tests/test_echonote_manifest.c — host test for OTA admission (§9.3).
#include <assert.h>
#include <string.h>

#include "echonote_manifest.h"

static void base(en_manifest_t *m, en_device_info_t *d) {
    memset(m, 0, sizeof(*m));
    m->schema = EN_MANIFEST_SCHEMA;
    m->partition_schema = 1;
    m->build = 110;
    m->image_size = 2u * 1024 * 1024;
    strcpy(m->product, "echonote-passport");
    strcpy(m->chip, "esp32c3");
    strcpy(m->board_id, "passport-standard");
    strcpy(m->channel, "stable");
    strcpy(m->url, "https://gitee.example/releases/1.1.0/app.bin");
    m->min_battery_pct = 40;

    memset(d, 0, sizeof(*d));
    strcpy(d->product, "echonote-passport");
    strcpy(d->chip, "esp32c3");
    strcpy(d->board_id, "passport-standard");
    d->partition_schema = 1;
    d->current_build = 100;
}

static void test_admit_ok(void) {
    en_manifest_t m; en_device_info_t d; base(&m, &d);
    assert(en_manifest_admit(&m, &d, false, 0x280000) == EN_MAN_OK);
}

static void test_version_ordering_numeric(void) {
    // "9" < "10" numerically but "9" > "10" lexicographically. §9.3 forbids strings.
    assert(en_build_compare(9, 10) < 0);
    assert(en_build_compare(10, 9) > 0);
    assert(en_build_compare(10, 10) == 0);
}

static void test_product_mismatch(void) {
    en_manifest_t m; en_device_info_t d; base(&m, &d);
    strcpy(m.product, "wrong-product");
    assert(en_manifest_admit(&m, &d, false, 0x280000) & EN_MAN_PRODUCT_MISMATCH);
}

static void test_board_and_part_mismatch(void) {
    en_manifest_t m; en_device_info_t d; base(&m, &d);
    strcpy(m.board_id, "passport-motion");
    assert(en_manifest_admit(&m, &d, false, 0x280000) & EN_MAN_BOARD_MISMATCH);
    base(&m, &d);
    m.partition_schema = 2;
    assert(en_manifest_admit(&m, &d, false, 0x280000) & EN_MAN_PART_MISMATCH);
}

static void test_downgrade_blocked_unless_local(void) {
    en_manifest_t m; en_device_info_t d; base(&m, &d);
    d.current_build = 200; m.build = 110; // remote downgrade
    assert(en_manifest_admit(&m, &d, false, 0x280000) & EN_MAN_UNAUTHORIZED_DL);
    // local rollback of already-verified image must be permitted (§9.3)
    assert(!(en_manifest_admit(&m, &d, true, 0x280000) & EN_MAN_UNAUTHORIZED_DL));
}

static void test_url_policy(void) {
    assert(en_manifest_url_allowed("https://host/app.bin"));
    assert(!en_manifest_url_allowed("http://host/app.bin"));
    assert(!en_manifest_url_allowed("ftp://host/app.bin"));
    assert(!en_manifest_url_allowed("https://user:pass@host/app.bin")); // credentials
    en_manifest_t m; en_device_info_t d; base(&m, &d);
    strcpy(m.url, "http://insecure/app.bin");
    assert(en_manifest_admit(&m, &d, false, 0x280000) & EN_MAN_BAD_URL);
}

static void test_size_guards(void) {
    en_manifest_t m; en_device_info_t d; base(&m, &d);
    m.image_size = 0;
    assert(en_manifest_admit(&m, &d, false, 0x280000) & EN_MAN_SIZE_ZERO);
    base(&m, &d);
    m.image_size = 3u * 1024 * 1024; // > 2.5 MiB partition
    assert(en_manifest_admit(&m, &d, false, 0x280000) & EN_MAN_SIZE_ZERO);
}

int main(void) {
    test_admit_ok();
    test_version_ordering_numeric();
    test_product_mismatch();
    test_board_and_part_mismatch();
    test_downgrade_blocked_unless_local();
    test_url_policy();
    test_size_guards();
    return 0;
}
