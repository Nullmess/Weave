#include "weave_boot_policy.h"
#include <mbedtls/sha256.h>
#include <string.h>

#include "weave_boot_layout.h"
#ifdef WEAVE_BOOT_FIRST_STAGE
static const uint8_t magic[8] = {'W','V','B','O','O','T','2',0};
#else
static const uint8_t magic[8] = {'W','V','B','O','O','T','1',0};
#endif
static size_t image_size(const WeaveBootTable* t) {
    return (uint32_t)t->bytes[72] | (uint32_t)t->bytes[73] << 8U |
           (uint32_t)t->bytes[74] << 16U | (uint32_t)t->bytes[75] << 24U;
}
bool weave_boot_table_valid(const WeaveBootTable* t) {
    if(!t || t->size < WEAVE_BOOT_HEADER_SIZE || t->size > WEAVE_BOOT_MAX_TABLE ||
       memcmp(t->bytes, magic, sizeof(magic))) return false;
    const size_t n = image_size(t);
    return n >= 8U && n <= WEAVE_BOOT_MAX_IMAGE &&
           t->size == WEAVE_BOOT_HEADER_SIZE + 32U * ((n + WEAVE_BOOT_PAGE_SIZE - 1U) / WEAVE_BOOT_PAGE_SIZE);
}
size_t weave_boot_image_size(const WeaveBootTable* t) {
    return weave_boot_table_valid(t) ? image_size(t) : 0;
}
bool weave_boot_digest_matches(const uint8_t expected[32], const uint8_t* data, size_t size) {
    uint8_t digest[32];
    if(!expected || !data || !size || mbedtls_sha256(data, size, digest, 0) != 0) return false;
    unsigned diff = 0;
    for(size_t i = 0; i < 32U; ++i) diff |= digest[i] ^ expected[i];
    return diff == 0;
}
bool weave_boot_manifest_matches(const WeaveBootTable* t, const uint8_t* data, size_t size) {
    return weave_boot_table_valid(t) && data && size && size <= WEAVE_BOOT_MAX_MANIFEST &&
           !memchr(data, 0, size) && weave_boot_digest_matches(t->bytes + 40U, data, size);
}
bool weave_boot_stage_matches(const WeaveBootTable* t, const uint8_t* data, size_t size) {
    return weave_boot_table_valid(t) && weave_boot_digest_matches(t->bytes + 8U, data, size);
}
bool weave_boot_page_matches(const WeaveBootTable* t, unsigned page, const uint8_t* data, size_t size) {
    const size_t total = weave_boot_image_size(t);
    if(!total || page >= 256U || (size_t)page * WEAVE_BOOT_PAGE_SIZE >= total) return false;
    const size_t remaining = total - (size_t)page * WEAVE_BOOT_PAGE_SIZE;
    const size_t expected = remaining > WEAVE_BOOT_PAGE_SIZE ? WEAVE_BOOT_PAGE_SIZE : remaining;
    return size == expected && weave_boot_digest_matches(t->bytes + WEAVE_BOOT_HEADER_SIZE + 32U * page, data, size);
}
