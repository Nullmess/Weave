#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <monocypher-ed25519.h>

/* Detached native-code authorization. This is not sandboxing: a signed FAP
 * retains native firmware privileges. The build owner's root must be trusted. */
#define WEAVE_FAP_AUTH_SIZE 104U
#define WEAVE_FAP_AUTH_MESSAGE_SIZE 40U
static inline int weave_fap_auth_hex_digit(char c) {
    if(c >= '0' && c <= '9') return c - '0';
    if(c >= 'a' && c <= 'f') return c - 'a' + 10;
    if(c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static inline bool weave_fap_auth_parse_key(const char* hex, uint8_t key[32]) {
    if(!hex || !key || strlen(hex) != 64U) return false;
    unsigned any = 0, different = 0;
    for(size_t i = 0; i < 32U; ++i) {
        const int a = weave_fap_auth_hex_digit(hex[2U*i]);
        const int b = weave_fap_auth_hex_digit(hex[2U*i+1U]);
        if(a < 0 || b < 0) return false;
        key[i] = (uint8_t)((a << 4) | b);
        any |= key[i];
        different |= key[i] ^ 255U;
    }
    return any && different;
}
static inline bool weave_fap_auth_verify(const uint8_t* record, size_t size,
    const uint8_t key[32], const uint8_t* expected, uint8_t digest[32]) {
    static const uint8_t magic[8] = {'W','V','F','S','I','G','1',0};
    if(!record || size != WEAVE_FAP_AUTH_SIZE || !key || !digest ||
       memcmp(record, magic, sizeof(magic)) ||
       (expected && memcmp(expected, record+8U, 32U)) ||
       crypto_ed25519_check(record+WEAVE_FAP_AUTH_MESSAGE_SIZE, key,
           record, WEAVE_FAP_AUTH_MESSAGE_SIZE) != 0) return false;
    memcpy(digest, record+8U, 32U);
    return true;
}

#ifdef WEAVE_NATIVE_FAP_AUTH
bool weave_fap_auth_verify_task(const uint8_t record[WEAVE_FAP_AUTH_SIZE],
    const uint8_t key[32], const uint8_t* expected, uint8_t digest[32]);
#endif
