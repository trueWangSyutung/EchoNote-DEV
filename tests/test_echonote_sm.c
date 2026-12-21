// tests/test_echonote_sm.c — host test for system state machine (§4).
#include <assert.h>

#include "echonote_sm.h"

static void step_ok(en_sys_state_t *s, en_sys_evt_t e) {
    en_sys_result_t r = en_sys_step(*s, e);
    assert(r.accepted);
    *s = r.next;
}

static void test_happy_recording_path(void) {
    en_sys_state_t s = EN_SYS_SELF_TEST;
    step_ok(&s, EN_EVT_SELF_OK);      assert(s == EN_SYS_IDLE);
    step_ok(&s, EN_EVT_START);        assert(s == EN_SYS_RECORDING);
    step_ok(&s, EN_EVT_PAUSE);        assert(s == EN_SYS_PAUSED);
    step_ok(&s, EN_EVT_RESUME);       assert(s == EN_SYS_RECORDING);
    step_ok(&s, EN_EVT_STOP);         assert(s == EN_SYS_FINALIZING);
    step_ok(&s, EN_EVT_COMMITTED);    assert(s == EN_SYS_IDLE);
}

static void test_ota_blocked_while_recording(void) {
    // During OTA a recording request returns BUSY (rejected) and vice versa (§4).
    en_sys_state_t s = EN_SYS_SELF_TEST;
    step_ok(&s, EN_EVT_SELF_OK);
    step_ok(&s, EN_EVT_OTA_BEGIN);    assert(s == EN_SYS_UPDATING);
    assert(!en_sys_step(s, EN_EVT_START).accepted);   // record refused
    assert(!en_sys_step(s, EN_EVT_SLEEP).accepted);   // sleep refused
    step_ok(&s, EN_EVT_OTA_FAIL);     assert(s == EN_SYS_IDLE);
}

static void test_record_blocked_while_updating(void) {
    en_sys_state_t s = EN_SYS_IDLE;
    en_sys_step(s, EN_EVT_OTA_BEGIN); // ok
    // OTA start refused while recording:
    en_sys_state_t r = EN_SYS_RECORDING;
    assert(!en_sys_step(r, EN_EVT_OTA_BEGIN).accepted);
    assert(s == EN_SYS_IDLE);
}

static void test_illegal_events_rejected(void) {
    en_sys_state_t s = EN_SYS_IDLE;
    assert(!en_sys_step(s, EN_EVT_PAUSE).accepted);
    assert(!en_sys_step(s, EN_EVT_RESUME).accepted);
    assert(!en_sys_step(s, EN_EVT_COMMITTED).accepted);
    en_sys_result_t bad = en_sys_step(s, EN_EVT_RESUME);
    assert(bad.next == EN_SYS_IDLE); // state unchanged on reject
}

static void test_sleep_wake_reboot(void) {
    en_sys_state_t s = EN_SYS_IDLE;
    step_ok(&s, EN_EVT_SLEEP);     assert(s == EN_SYS_SLEEP);
    step_ok(&s, EN_EVT_WAKE);      assert(s == EN_SYS_BOOT);
    // finalizing must commit before it can be considered "no open session"
    assert(en_sys_can_sleep(EN_SYS_FINALIZING) == false);
    assert(en_sys_can_sleep(EN_SYS_IDLE) == true);
}

static void test_arbitration_predicates(void) {
    assert(en_sys_recording_active(EN_SYS_RECORDING));
    assert(en_sys_recording_active(EN_SYS_PAUSED));
    assert(en_sys_recording_active(EN_SYS_FINALIZING));
    assert(!en_sys_recording_active(EN_SYS_IDLE));
    assert(en_sys_can_record(EN_SYS_IDLE));
    assert(!en_sys_can_record(EN_SYS_UPDATING));
    assert(en_sys_can_start_ota(EN_SYS_IDLE));
    assert(!en_sys_can_start_ota(EN_SYS_RECORDING));
}

int main(void) {
    test_happy_recording_path();
    test_ota_blocked_while_recording();
    test_record_blocked_while_updating();
    test_illegal_events_rejected();
    test_sleep_wake_reboot();
    test_arbitration_predicates();
    return 0;
}
