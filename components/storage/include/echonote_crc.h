// components/storage/include/echonote_crc.h
#pragma once
#include <stddef.h>
#include <stdint.h>

// IEEE CRC-32 (poly 0xEDB88320, reflected), init 0xFFFFFFFF, final xor 0xFFFFFFFF.
// Matches zlib/ESP rom crc32 for a byte stream — used for block header self-check.
uint32_t en_crc32(const void *data, size_t len);
