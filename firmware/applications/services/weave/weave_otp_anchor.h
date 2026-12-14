#pragma once
#include "weave_hardware_policy.h"

/* SCons passe chaque init OTP en 8 mots big-endian, init C direct gardé pour standalone */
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

/* Journal OTP interne lecture seule, pas d'écriture flash ni provisioning, fenêtre requise */
#define WEAVE_OTP_ANCHOR_RECORD_SIZE 144U
/* 0..7 magic, 8..39 scope, 40..47 génération LE, 48..79 digest, 80..143 signature Ed25519 */
#define WEAVE_OTP_ANCHOR_SIGNED_SIZE 80U
extern const uint8_t weave_otp_anchor_magic[8];
WeaveTrustResult weave_otp_anchor_scan(const volatile uint8_t* bytes, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], WeaveTrustAnchor* out);
/* Lit OTP STM32WB réelle, jamais d'écriture, offset validé par provisioning, pas de défaut */
WeaveTrustResult weave_otp_anchor_read_hardware(uint32_t offset, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], WeaveTrustAnchor* out);

/* Ajout interne, programme un doubleword effaçable une fois, magic écrit en dernier */
typedef bool (*WeaveOtpProgramWord)(void* context, size_t offset, uint64_t word);
WeaveTrustResult weave_otp_anchor_advance(const volatile uint8_t* bytes, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], const WeaveTrustAnchor* expected,
    const uint8_t candidate[WEAVE_OTP_ANCHOR_RECORD_SIZE], WeaveOtpProgramWord program_word,
    void* context, WeaveTrustAnchor* out);
/* Vérifie digest SHA-256 contre génération commit, ne prouve pas une root immuable */
WeaveTrustResult weave_otp_anchor_verify_digest(const volatile uint8_t* bytes, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], const uint8_t digest[32]);

/* Compilé seulement dans builds provisionnés, pas API SDK, provisioning réserve fenêtre OTP */
#ifdef WEAVE_OTP_PROVISIONING_ENABLED
WeaveTrustResult weave_otp_anchor_advance_hardware(const WeaveTrustAnchor* expected,
    const uint8_t candidate[WEAVE_OTP_ANCHOR_RECORD_SIZE], WeaveTrustAnchor* out);
#endif
