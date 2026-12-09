#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Private authenticated CPU1 update format. The exact table is pinned by the
 * provisioned OTP journal. No trust is derived from a mutable SD signature. */
#define WEAVE_BOOT_TABLE_NAME "weave.boot"
#define WEAVE_BOOT_HEADER_SIZE 76U
#define WEAVE_BOOT_PAGE_SIZE 4096U
#define WEAVE_BOOT_MAX_IMAGE (256U * WEAVE_BOOT_PAGE_SIZE)
#define WEAVE_BOOT_MAX_TABLE (WEAVE_BOOT_HEADER_SIZE + 256U * 32U)
#define WEAVE_BOOT_MAX_MANIFEST (16U * 1024U)
typedef struct {
    size_t size;
    uint8_t bytes[WEAVE_BOOT_MAX_TABLE];
} WeaveBootTable;
bool weave_boot_table_valid(const WeaveBootTable* table);
bool weave_boot_digest_matches(const uint8_t expected[32], const uint8_t* data, size_t size);
bool weave_boot_manifest_matches(const WeaveBootTable*, const uint8_t*, size_t);
bool weave_boot_stage_matches(const WeaveBootTable*, const uint8_t*, size_t);
size_t weave_boot_image_size(const WeaveBootTable*);
bool weave_boot_page_matches(const WeaveBootTable*, unsigned page, const uint8_t*, size_t);
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
bool weave_boot_table_authorized(const WeaveBootTable*);
#endif
