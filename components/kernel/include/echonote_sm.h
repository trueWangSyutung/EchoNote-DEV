// components/kernel/include/echonote_sm.h
// System / connectivity / sync state machines + resource arbitration (§4).
// Pure logic, host-testable. No RTOS/ESP dependency.
#pragma once

#include <stdbool.h>

typedef enum {
    EN_SYS_BOOT = 0,
    EN_SYS_SELF_TEST,
    EN_SYS_IDLE,
    EN_SYS_RECORDING,
    EN_SYS_PAUSED,
    EN_SYS_FINALIZING,
    EN_SYS_UPDATING,
    EN_SYS_SLEEP,
    EN_SYS_SAFE_MODE,
    EN_SYS_STATE_COUNT
} en_sys_state_t;

typedef enum {
    EN_EVT_SELF_OK = 0,   // boot self-test passed
    EN_EVT_SELF_FAIL,     // critical self-test failure (pending image -> rollback)
    EN_EVT_START,         // begin recording
    EN_EVT_PAUSE,
    EN_EVT_RESUME,
    EN_EVT_STOP,          // stop/finalize requested (user, low-batt, storage full)
    EN_EVT_COMMITTED,     // FINALIZING submitted index
    EN_EVT_OTA_BEGIN,     // all OTA preconditions satisfied
    EN_EVT_OTA_REBOOT,    // image verified, boot partition switched
    EN_EVT_OTA_FAIL,      // download/verify failed before switch
    EN_EVT_SLEEP,
    EN_EVT_WAKE,
} en_sys_evt_t;

typedef enum {
    EN_LINK_DISCONNECTED = 0,
    EN_LINK_BLE,
    EN_LINK_WIFI,
} en_link_state_t;

typedef enum {
    EN_SYNC_IDLE = 0,
    EN_SYNC_STREAMING,   // live blocks forwarded as they commit
    EN_SYNC_BACKFILL,    // sending history after reconnect
    EN_SYNC_RETRY,       // window stalled, waiting ACK timeout/backoff
} en_sync_state_t;

// Result of attempting a state transition.
typedef struct {
    en_sys_state_t next;
    bool           accepted;
} en_sys_result_t;

// Advance the system state machine. Illegal events are rejected (accepted=false,
// state unchanged) so callers cannot smuggle a transition.
en_sys_result_t en_sys_step(en_sys_state_t s, en_sys_evt_t e);

// ---- Resource arbitration (§4) ----
// Recording occupies capture+storage; OTA is exclusive of recording, backfill, TTS.
bool en_sys_recording_active(en_sys_state_t s);   // RECORDING/PAUSED/FINALIZING
bool en_sys_can_record(en_sys_state_t s);         // only IDLE may start
bool en_sys_can_start_ota(en_sys_state_t s);      // only IDLE may begin a write
bool en_sys_can_sleep(en_sys_state_t s);          // no open session, committed
