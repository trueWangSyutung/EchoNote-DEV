// components/security/include/en_auth.h
// Command authorization policy (design doc §3, §5; user constraints). Pure logic.
//
// Rules that must hold and are therefore unit-tested rather than scattered:
//   * Scanning / pairing initiation is NOT authorization. A command on a
//     sensitive characteristic is allowed only over a connection that has
//     completed LE Secure Connections (sc_verified) AND is bound to THIS device.
//     If Secure Connections cannot be verified the command is DENIED — the
//     firmware must never silently fall back to an unauthenticated/MITM-able link.
//   * Local destructive actions (unbind, factory reset) require a physical
//     device confirmation (the OK key), independent of any connection.
#pragma once

#include <stdbool.h>

typedef enum {
    EN_OP_RECORD_CTRL = 0, // start / pause / resume / stop recording
    EN_OP_STREAM,          // live audio notification enable
    EN_OP_HISTORY_READ,    // query / fetch stored recordings
    EN_OP_AI_FEED,         // receive transcript / translation / summary
    EN_OP_DEVICE_MANAGE,   // settings, unbind initiation, marker writes
    EN_OP_OTA,             // firmware update trigger
    EN_OP_FACTORY_RESET,   // wipe all user data (always needs the OK key)
    EN_OP__COUNT
} en_op_t;

typedef struct {
    bool connected;      // an ATT connection is currently open
    bool sc_verified;    // link is encrypted via LE Secure Connections (LESC)
    bool bound;          // paired/bound to this specific device identity
    bool physical_ok;    // the on-device OK key was just confirmed
} en_auth_ctx_t;

// True if ctx authorizes the operation. Never grants on !sc_verified for remote
// operations; EN_OP_FACTORY_RESET is gated purely on physical_ok.
bool en_auth_allow(en_op_t op, const en_auth_ctx_t *ctx);
