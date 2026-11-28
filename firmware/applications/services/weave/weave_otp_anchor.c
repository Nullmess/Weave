#include "weave_otp_anchor.h"
#include <monocypher-ed25519.h>

const uint8_t weave_otp_anchor_magic[8] = {'W','V','O','T','P','A','1',0};
static bool equal(const uint8_t* a, const uint8_t* b, size_t n) {
    unsigned diff = 0;
    for(size_t i = 0; i < n; ++i) diff |= a[i] ^ b[i];
    return diff == 0;
}
static bool erased(const uint8_t* p, size_t n) {
    unsigned diff = 0;
    for(size_t i = 0; i < n; ++i) diff |= p[i] ^ 0xffU;
    return diff == 0;
}
WeaveTrustResult weave_otp_anchor_scan(const volatile uint8_t* bytes, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], WeaveTrustAnchor* out) {
    if(!out) return WeaveTrustInvalid;
    *out = (WeaveTrustAnchor){0};
    if(!bytes || !scope || !root_key || !size || size > 1024U ||
       size % WEAVE_OTP_ANCHOR_RECORD_SIZE) return WeaveTrustInvalid;
    /* Reject obviously unprovisioned roots. The trusted caller must authenticate
     * the actual key and ensure its Ed25519 key generation was valid. */
    uint8_t zero[32] = {0};
    if(equal(root_key, zero, sizeof(zero)) || erased(root_key, 32))
        return WeaveTrustUnavailable;
    WeaveTrustAnchor latest = {0};
    bool found = false, gap = false;
    for(size_t pos = 0; pos < size; pos += WEAVE_OTP_ANCHOR_RECORD_SIZE) {
        uint8_t record[WEAVE_OTP_ANCHOR_RECORD_SIZE];
        for(size_t i = 0; i < sizeof(record); ++i) record[i] = bytes[pos+i];
        if(erased(record, sizeof(record))) { gap = true; continue; }
        /* No skipping partial writes, invalid records or holes: fail closed. */
        if(gap || !equal(record, weave_otp_anchor_magic, 8) ||
           !equal(record+8, scope, 32) ||
           crypto_ed25519_check(record+WEAVE_OTP_ANCHOR_SIGNED_SIZE, root_key,
             record, WEAVE_OTP_ANCHOR_SIGNED_SIZE) != 0) return WeaveTrustRejected;
        uint64_t generation = 0;
        for(unsigned i = 0; i < 8; ++i) generation |= (uint64_t)record[40+i] << (8U*i);
        if(!generation || (found && (latest.generation == UINT64_MAX ||
           generation != latest.generation + 1U))) return WeaveTrustRejected;
        latest.generation = generation;
        for(unsigned i = 0; i < 32; ++i) latest.digest[i] = record[48+i];
        found = true;
    }
    if(!found) return WeaveTrustUnavailable;
    *out = latest;
    return WeaveTrustOk;
}

static bool anchor_equal(const WeaveTrustAnchor* a, const WeaveTrustAnchor* b) {
    return a->generation == b->generation && equal(a->digest, b->digest, 32);
}
static bool otp_matches(const volatile uint8_t* p, const uint8_t* expected, size_t n) {
    unsigned diff = 0;
    for(size_t i = 0; i < n; ++i) diff |= p[i] ^ expected[i];
    return diff == 0;
}
/* Recover only a final, uncommitted slot with an erased magic word. The
 * committed prefix must still verify; no hole or committed corruption can
 * be hidden by recovery. Already programmed words must match the signed
 * candidate and form a prefix of the actual programming order. */
static bool recover_slot(const volatile uint8_t* bytes, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], const uint8_t* record,
    WeaveTrustAnchor* current, size_t* position) {
    static const uint8_t ff[8] = {255,255,255,255,255,255,255,255};
    size_t pos = 0;
    while(pos < size && !otp_matches(bytes+pos, ff, 8U)) pos += WEAVE_OTP_ANCHOR_RECORD_SIZE;
    if(pos == size) return false;
    if(pos) {
        if(weave_otp_anchor_scan(bytes, pos, scope, root_key, current) != WeaveTrustOk)
            return false;
    } else *current = (WeaveTrustAnchor){0};
    bool missing = false, written = false;
    for(size_t i = 8; i < WEAVE_OTP_ANCHOR_RECORD_SIZE; i += 8U) {
        if(erased(record+i, 8U)) {
            if(!otp_matches(bytes+pos+i, ff, 8U)) return false;
        } else if(otp_matches(bytes+pos+i, ff, 8U)) {
            missing = true;
        } else {
            if(missing || !otp_matches(bytes+pos+i, record+i, 8U)) return false;
            written = true;
        }
    }
    if(!written) return false;
    for(size_t i = pos + WEAVE_OTP_ANCHOR_RECORD_SIZE; i < size; i += 8U)
        if(!otp_matches(bytes+i, ff, 8U)) return false;
    *position = pos;
    return true;
}
WeaveTrustResult weave_otp_anchor_advance(const volatile uint8_t* bytes, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], const WeaveTrustAnchor* expected,
    const uint8_t candidate[WEAVE_OTP_ANCHOR_RECORD_SIZE], WeaveOtpProgramWord program_word,
    void* context, WeaveTrustAnchor* out) {
    if(!out) return WeaveTrustInvalid;
    /* Permit expected/out alias; make a single trusted copy of inputs. */
    WeaveTrustAnchor prior = {0};
    if(expected) prior = *expected;
    *out = (WeaveTrustAnchor){0};
    if(!bytes || !scope || !root_key || !expected || !candidate || !program_word ||
       !size || size > 1024U || size % WEAVE_OTP_ANCHOR_RECORD_SIZE) return WeaveTrustInvalid;
    uint8_t record[WEAVE_OTP_ANCHOR_RECORD_SIZE];
    for(size_t i = 0; i < sizeof(record); ++i) record[i] = candidate[i];
    WeaveTrustAnchor next, current;
    WeaveTrustResult result = weave_otp_anchor_scan(record, sizeof(record), scope, root_key, &next);
    if(result != WeaveTrustOk) return result;
    result = weave_otp_anchor_scan(bytes, size, scope, root_key, &current);
    size_t pos = 0;
    bool recovering = false;
    if(result == WeaveTrustRejected) {
        recovering = recover_slot(bytes, size, scope, root_key, record, &current, &pos);
        if(!recovering) return result;
    } else if(result != WeaveTrustOk && result != WeaveTrustUnavailable) return result;
    /* No implicit provisioning of a nonzero starting generation. A retry of an
     * already committed identical record never consumes another OTP word. */
    if(prior.generation == UINT64_MAX || next.generation != prior.generation + 1U)
        return WeaveTrustConflict;
    if(result == WeaveTrustOk && anchor_equal(&current, &next)) {
        *out = current;
        return WeaveTrustOk;
    }
    if(!anchor_equal(&prior, &current)) return WeaveTrustConflict;
    if(!recovering) {
        while(pos < size && bytes[pos] != 0xffU) pos += sizeof(record);
        if(pos == size) return WeaveTrustUnavailable;
    }
    uint8_t ff[8] = {255,255,255,255,255,255,255,255};
    /* Never program an all-ones doubleword (ECC would still be programmed).
     * Recheck the destination before the first irreversible write. */
    for(size_t i = 0; i < sizeof(record); i += 8U)
        if(!otp_matches(bytes + pos + i, ff, 8U) &&
           (!recovering || !i || !otp_matches(bytes+pos+i, record+i, 8U)))
            return WeaveTrustConflict;
    for(size_t step = 1; step <= sizeof(record)/8U; ++step) {
        size_t i = (step % (sizeof(record)/8U))*8U;
        uint64_t word = 0;
        for(unsigned j = 0; j < 8; ++j) word |= (uint64_t)record[i+j] << (j*8U);
        if(otp_matches(bytes+pos+i, record+i, 8U)) continue;
        if(!otp_matches(bytes+pos+i, ff, 8U)) return WeaveTrustConflict;
        if(word != UINT64_MAX && !program_word(context, pos+i, word)) return WeaveTrustRejected;
        if(!otp_matches(bytes+pos+i, record+i, 8U)) return WeaveTrustRejected;
    }
    result = weave_otp_anchor_scan(bytes, size, scope, root_key, &current);
    if(result != WeaveTrustOk) return result;
    if(!anchor_equal(&current, &next)) return WeaveTrustRejected;
    *out = current;
    return WeaveTrustOk;
}
WeaveTrustResult weave_otp_anchor_verify_digest(const volatile uint8_t* bytes, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], const uint8_t digest[32]) {
    if(!digest) return WeaveTrustInvalid;
    WeaveTrustAnchor current;
    WeaveTrustResult result = weave_otp_anchor_scan(bytes, size, scope, root_key, &current);
    if(result != WeaveTrustOk) return result;
    return equal(current.digest, digest, 32) ? WeaveTrustOk : WeaveTrustRejected;
}
