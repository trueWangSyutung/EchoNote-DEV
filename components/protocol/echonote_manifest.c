// components/protocol/echonote_manifest.c
#include "echonote_manifest.h"

#include <string.h>

int en_build_compare(int a, int b) {
    return (a > b) - (a < b);
}

bool en_manifest_url_allowed(const char *url) {
    if (!url) return false;
    static const char https[] = "https://";
    const size_t hlen = sizeof(https) - 1;
    if (strncmp(url, https, hlen) != 0) return false; // rejects http/file/ftp/etc.
    const char *rest = url + hlen;
    if (*rest == '\0') return false;
    // Reject embedded userinfo (scheme://user:pass@host) — credentials in URL.
    const char *slash = strchr(rest, '/');
    const char *authority = slash ? slash : rest; // up to first '/'
    if (memchr(rest, '@', (size_t)(authority - rest)) != NULL) return false;
    return true;
}

en_manifest_reject_t en_manifest_admit(const en_manifest_t *m,
                                       const en_device_info_t *dev,
                                       bool is_local_rollback,
                                       uint32_t app_partition_limit) {
    if (!m || !dev) return EN_MAN_BAD_SCHEMA;
    en_manifest_reject_t r = EN_MAN_OK;

    if (m->schema != EN_MANIFEST_SCHEMA) r |= EN_MAN_BAD_SCHEMA;
    if (strcmp(m->product, dev->product) != 0) r |= EN_MAN_PRODUCT_MISMATCH;
    if (strcmp(m->chip, dev->chip) != 0) r |= EN_MAN_CHIP_MISMATCH;
    if (strcmp(m->board_id, dev->board_id) != 0) r |= EN_MAN_BOARD_MISMATCH;
    if (m->partition_schema != dev->partition_schema) r |= EN_MAN_PART_MISMATCH;

    if (m->image_size == 0) r |= EN_MAN_SIZE_ZERO;
    else if (app_partition_limit != 0 && m->image_size > app_partition_limit) {
        r |= EN_MAN_SIZE_ZERO; // reuse as "does not fit"; size guard
    }

    if (!en_manifest_url_allowed(m->url)) r |= EN_MAN_BAD_URL;

    // Remote downgrade rule: a lower build than current is rejected unless this
    // is an explicitly-flagged local recovery of an already-verified image.
    if (en_build_compare(m->build, dev->current_build) < 0 && !is_local_rollback) {
        r |= EN_MAN_UNAUTHORIZED_DL;
    }
    return r;
}
