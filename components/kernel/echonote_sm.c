// components/kernel/echonote_sm.c
#include "echonote_sm.h"

static en_sys_result_t keep(en_sys_state_t s) {
    en_sys_result_t r = { .next = s, .accepted = false };
    return r;
}
static en_sys_result_t to(en_sys_state_t n) {
    en_sys_result_t r = { .next = n, .accepted = true };
    return r;
}

en_sys_result_t en_sys_step(en_sys_state_t s, en_sys_evt_t e) {
    switch (s) {
    case EN_SYS_SELF_TEST:
        if (e == EN_EVT_SELF_OK)   return to(EN_SYS_IDLE);
        if (e == EN_EVT_SELF_FAIL) return to(EN_SYS_SAFE_MODE);
        break;
    case EN_SYS_IDLE:
        if (e == EN_EVT_START)     return to(EN_SYS_RECORDING);
        if (e == EN_EVT_OTA_BEGIN) return to(EN_SYS_UPDATING);
        if (e == EN_EVT_SLEEP)     return to(EN_SYS_SLEEP);
        break;
    case EN_SYS_RECORDING:
        if (e == EN_EVT_PAUSE)     return to(EN_SYS_PAUSED);
        if (e == EN_EVT_STOP)      return to(EN_SYS_FINALIZING);
        break;
    case EN_SYS_PAUSED:
        if (e == EN_EVT_RESUME)    return to(EN_SYS_RECORDING);
        if (e == EN_EVT_STOP)      return to(EN_SYS_FINALIZING);
        break;
    case EN_SYS_FINALIZING:
        if (e == EN_EVT_COMMITTED) return to(EN_SYS_IDLE);
        break;
    case EN_SYS_UPDATING:
        if (e == EN_EVT_OTA_FAIL)   return to(EN_SYS_IDLE);
        if (e == EN_EVT_OTA_REBOOT) return to(EN_SYS_BOOT);
        break;
    case EN_SYS_SLEEP:
        if (e == EN_EVT_WAKE) return to(EN_SYS_BOOT);
        break;
    case EN_SYS_SAFE_MODE:
        if (e == EN_EVT_WAKE) return to(EN_SYS_BOOT);
        break;
    case EN_SYS_BOOT:
    default:
        break;
    }
    return keep(s);
}

bool en_sys_recording_active(en_sys_state_t s) {
    return s == EN_SYS_RECORDING || s == EN_SYS_PAUSED || s == EN_SYS_FINALIZING;
}

bool en_sys_can_record(en_sys_state_t s) {
    // Only the idle state may start a session; UPDATING answers BUSY (§4).
    return s == EN_SYS_IDLE;
}

bool en_sys_can_start_ota(en_sys_state_t s) {
    // OTA may only begin writing an image from IDLE (never mid-recording).
    return s == EN_SYS_IDLE;
}

bool en_sys_can_sleep(en_sys_state_t s) {
    // Deep sleep requires no open session; FINALIZING must commit first (§11).
    return s == EN_SYS_IDLE;
}
