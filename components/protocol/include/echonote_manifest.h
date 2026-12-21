// components/protocol/include/echonote_manifest.h
// OTA release-manifest admission rules (design doc §9.3). Pure logic.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define EN_MAN_MAX 40u

typedef struct {
    int      schema;             // must equal EN_MANIFEST_SCHEMA
    int      partition_schema;   // must equal device's frozen layout schema
    int      build;              // numeric ordering key (§9.3)
    uint32_t image_size;         // app.bin bytes
    char     product[EN_MAN_MAX];
    char     chip[EN_MAN_MAX];
    char     board_id[EN_MAN_MAX];
    char     channel[EN_MAN_MAX];
    char     url[EN_MAN_MAX * 3];
    uint8_t  min_battery_pct;
} en_manifest_t;

typedef struct {
    char     product[EN_MAN_MAX];
    char     chip[EN_MAN_MAX];
    char     board_id[EN_MAN_MAX];
    int      partition_schema;
    int      current_build;
} en_device_info_t;

#define EN_MANIFEST_SCHEMA 1

// Bit-flag rejection reasons; 0 means "admitted for the download stage".
typedef enum {
    EN_MAN_OK              = 0,
    EN_MAN_BAD_SCHEMA      = 1u << 0,
    EN_MAN_PRODUCT_MISMATCH= 1u << 1,
    EN_MAN_CHIP_MISMATCH   = 1u << 2,
    EN_MAN_BOARD_MISMATCH  = 1u << 3,
    EN_MAN_PART_MISMATCH   = 1u << 4,
    EN_MAN_UNAUTHORIZED_DL = 1u << 5, // remote downgrade without local-recovery flag
    EN_MAN_BAD_URL         = 1u << 6,
    EN_MAN_SIZE_ZERO       = 1u << 7,
} en_manifest_reject_t;

// Numeric build comparison: returns <0, 0, >0. NOT lexicographic (§9.3).
int en_build_compare(int a, int b);

// True for https URLs with no embedded userinfo/credentials (§9.3, §12).
bool en_manifest_url_allowed(const char *url);

// Evaluate admission. is_local_rollback permits a lower build (already-verified
// recovery image must not be blocked by the remote downgrade rule, §9.3).
en_manifest_reject_t en_manifest_admit(const en_manifest_t *m,
                                       const en_device_info_t *dev,
                                       bool is_local_rollback,
                                       uint32_t app_partition_limit);
