// tests/test_echonote_auth.c — host test for the command authorization gate.
#include <assert.h>

#include "en_auth.h"

static en_auth_ctx_t ctx(bool c, bool sc, bool b, bool ok) {
    en_auth_ctx_t x;
    x.connected = c;
    x.sc_verified = sc;
    x.bound = b;
    x.physical_ok = ok;
    return x;
}

static void test_unverified_link_is_never_enough(void) {
    // Encrypted-but-not-LESC (sc_verified=false): remote ops must be denied even
    // though the connection looks encrypted and is bound. This is the "no silent
    // downgrade" guarantee.
    en_auth_ctx_t x = ctx(true, false, true, false);
    assert(!en_auth_allow(EN_OP_RECORD_CTRL, &x));
    assert(!en_auth_allow(EN_OP_HISTORY_READ, &x));
    assert(!en_auth_allow(EN_OP_DEVICE_MANAGE, &x));
    assert(!en_auth_allow(EN_OP_OTA, &x));
}

static void test_missing_link_or_bound(void) {
    assert(!en_auth_allow(EN_OP_RECORD_CTRL, &(en_auth_ctx_t){0}));   // fully empty
    en_auth_ctx_t not_connected = ctx(false, true, true, false);
    assert(!en_auth_allow(EN_OP_STREAM, &not_connected));
    en_auth_ctx_t not_bound = ctx(true, true, false, false);
    assert(!en_auth_allow(EN_OP_HISTORY_READ, &not_bound));
}

static void test_fully_authorized_allows_all_remote(void) {
    en_auth_ctx_t x = ctx(true, true, true, false);
    assert(en_auth_allow(EN_OP_RECORD_CTRL, &x));
    assert(en_auth_allow(EN_OP_STREAM, &x));
    assert(en_auth_allow(EN_OP_HISTORY_READ, &x));
    assert(en_auth_allow(EN_OP_AI_FEED, &x));
    assert(en_auth_allow(EN_OP_DEVICE_MANAGE, &x));
    assert(en_auth_allow(EN_OP_OTA, &x));
}

static void test_factory_reset_needs_only_physical(void) {
    // Factory reset works with no connection at all, only the OK key.
    en_auth_ctx_t offline_confirm = ctx(false, false, false, true);
    assert(en_auth_allow(EN_OP_FACTORY_RESET, &offline_confirm));
    // But a remote link without the physical OK cannot wipe.
    en_auth_ctx_t remote_only = ctx(true, true, true, false);
    assert(!en_auth_allow(EN_OP_FACTORY_RESET, &remote_only));
    // Physical OK does not by itself authorize remote commands.
    assert(!en_auth_allow(EN_OP_OTA, &offline_confirm));
}

static void test_unknown_op_denied(void) {
    en_auth_ctx_t x = ctx(true, true, true, true);
    assert(!en_auth_allow((en_op_t)999, &x));
    assert(!en_auth_allow(EN_OP__COUNT, &x));
}

int main(void) {
    test_unverified_link_is_never_enough();
    test_missing_link_or_bound();
    test_fully_authorized_allows_all_remote();
    test_factory_reset_needs_only_physical();
    test_unknown_op_denied();
    return 0;
}
