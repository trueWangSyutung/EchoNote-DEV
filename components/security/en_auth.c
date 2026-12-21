// components/security/en_auth.c
#include "en_auth.h"

// Remote commands require an authenticated, LESC-encrypted, bound connection.
static bool remote_ok(const en_auth_ctx_t *ctx) {
    return ctx->connected && ctx->sc_verified && ctx->bound;
}

bool en_auth_allow(en_op_t op, const en_auth_ctx_t *ctx) {
    switch (op) {
        case EN_OP_FACTORY_RESET:
            // Local destructive wipe: physical confirmation only.
            return ctx->physical_ok;
        case EN_OP_RECORD_CTRL:
        case EN_OP_STREAM:
        case EN_OP_HISTORY_READ:
        case EN_OP_AI_FEED:
        case EN_OP_DEVICE_MANAGE:
        case EN_OP_OTA:
            return remote_ok(ctx);
        default:
            return false; // unknown op: deny
    }
}
