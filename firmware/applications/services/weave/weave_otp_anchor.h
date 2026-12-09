#pragma once
#include "weave_hardware_policy.h"

/* SCons passes each OTP initializer as eight big-endian numeric words to
 * avoid shell brace expansion. Preserve the direct-C initializer interface
 * for standalone builds and host tests. No default key or scope is supplied. */
#define WEAVE_OTP_WORD_BYTES(w) \
    ((w) >> 24) & 0xffU, ((w) >> 16) & 0xffU, ((w) >> 8) & 0xffU, (w) & 0xffU

#if defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD0) || \
    defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD1) || \
    defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD2) || \
    defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD3) || \
    defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD4) || \
    defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD5) || \
    defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD6) || \
    defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD7)
#if defined(WEAVE_BOOT_OTP_ROOT_KEY) || !defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD0) || \
    !defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD1) || \
    !defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD2) || \
    !defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD3) || \
    !defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD4) || \
    !defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD5) || \
    !defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD6) || \
    !defined(WEAVE_BOOT_OTP_ROOT_KEY_WORD7)
#error "Ambiguous or incomplete OTP initializer words"
#endif
#define WEAVE_BOOT_OTP_ROOT_KEY { \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_ROOT_KEY_WORD0), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_ROOT_KEY_WORD1), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_ROOT_KEY_WORD2), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_ROOT_KEY_WORD3), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_ROOT_KEY_WORD4), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_ROOT_KEY_WORD5), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_ROOT_KEY_WORD6), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_ROOT_KEY_WORD7) \
}
#endif

#if defined(WEAVE_BOOT_OTP_SCOPE_WORD0) || \
    defined(WEAVE_BOOT_OTP_SCOPE_WORD1) || \
    defined(WEAVE_BOOT_OTP_SCOPE_WORD2) || \
    defined(WEAVE_BOOT_OTP_SCOPE_WORD3) || \
    defined(WEAVE_BOOT_OTP_SCOPE_WORD4) || \
    defined(WEAVE_BOOT_OTP_SCOPE_WORD5) || \
    defined(WEAVE_BOOT_OTP_SCOPE_WORD6) || \
    defined(WEAVE_BOOT_OTP_SCOPE_WORD7)
#if defined(WEAVE_BOOT_OTP_SCOPE) || !defined(WEAVE_BOOT_OTP_SCOPE_WORD0) || \
    !defined(WEAVE_BOOT_OTP_SCOPE_WORD1) || \
    !defined(WEAVE_BOOT_OTP_SCOPE_WORD2) || \
    !defined(WEAVE_BOOT_OTP_SCOPE_WORD3) || \
    !defined(WEAVE_BOOT_OTP_SCOPE_WORD4) || \
    !defined(WEAVE_BOOT_OTP_SCOPE_WORD5) || \
    !defined(WEAVE_BOOT_OTP_SCOPE_WORD6) || \
    !defined(WEAVE_BOOT_OTP_SCOPE_WORD7)
#error "Ambiguous or incomplete OTP initializer words"
#endif
#define WEAVE_BOOT_OTP_SCOPE { \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_SCOPE_WORD0), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_SCOPE_WORD1), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_SCOPE_WORD2), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_SCOPE_WORD3), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_SCOPE_WORD4), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_SCOPE_WORD5), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_SCOPE_WORD6), \
    WEAVE_OTP_WORD_BYTES(WEAVE_BOOT_OTP_SCOPE_WORD7) \
}
#endif

/* Internal, read-only OTP journal format. No allocation of factory OTP,
 * provisioning or flash writes. The caller must supply an exclusively reserved
 * window and a public key authenticated by the immutable boot root. */
#define WEAVE_OTP_ANCHOR_RECORD_SIZE 144U
/* 0..7 magic, 8..39 scope, 40..47 generation (LE), 48..79 digest,
 * 80..143 Ed25519 signature over the first 80 bytes. */
#define WEAVE_OTP_ANCHOR_SIGNED_SIZE 80U
extern const uint8_t weave_otp_anchor_magic[8];
WeaveTrustResult weave_otp_anchor_scan(const volatile uint8_t* bytes, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], WeaveTrustAnchor* out);
/* Read actual STM32WB OTP, never write. Offset must be approved by provisioning;
 * no default OTP location is selected. */
WeaveTrustResult weave_otp_anchor_read_hardware(uint32_t offset, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], WeaveTrustAnchor* out);

/* Internal append transaction. Caller owns a provisioned, serialized window;
 * candidate is an offline-signed record, and the prior anchor must match.
 * program_word must program one erased doubleword durably (no erase/rewrite).
 * The magic doubleword is written last. A torn slot fails closed on read.
 * Advance can resume only the final slot with erased magic and a matching
 * signed candidate; already programmed doublewords are never rewritten. */
typedef bool (*WeaveOtpProgramWord)(void* context, size_t offset, uint64_t word);
WeaveTrustResult weave_otp_anchor_advance(const volatile uint8_t* bytes, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], const WeaveTrustAnchor* expected,
    const uint8_t candidate[WEAVE_OTP_ANCHOR_RECORD_SIZE], WeaveOtpProgramWord program_word,
    void* context, WeaveTrustAnchor* out);
/* Verify a precomputed SHA-256 digest against the exact committed generation.
 * A matching digest alone does not establish an immutable boot root. */
WeaveTrustResult weave_otp_anchor_verify_digest(const volatile uint8_t* bytes, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], const uint8_t digest[32]);

/* Only compiled into explicitly provisioned builds; not a public SDK API.
 * The provisioning owner must reserve the OTP window outside factory data,
 * authenticate the root key, serialize the operation and approve the write. */
#ifdef WEAVE_OTP_PROVISIONING_ENABLED
WeaveTrustResult weave_otp_anchor_advance_hardware(const WeaveTrustAnchor* expected,
    const uint8_t candidate[WEAVE_OTP_ANCHOR_RECORD_SIZE], WeaveTrustAnchor* out);
#endif
