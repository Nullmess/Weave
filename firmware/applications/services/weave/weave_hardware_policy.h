#pragma once
/* Internal policy building blocks. No native FAP isolation or hardware counter
 * is enabled by these functions. Do not export as an SDK security guarantee. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WEAVE_TRUST_DIGEST_SIZE 32U

typedef struct {
    uint64_t generation;
    uint8_t digest[WEAVE_TRUST_DIGEST_SIZE];
} WeaveTrustAnchor;

typedef enum {
    WeaveTrustOk,
    WeaveTrustUnavailable,
    WeaveTrustRejected,
    WeaveTrustConflict,
    WeaveTrustInvalid,
} WeaveTrustResult;

/* A future privileged backend must bind each scope to a distinct, provisioned
 * anchor, protect it against reset/replay, and atomically compare+advance both
 * generation and digest. No fallback to the SD card or ordinary flash.
 * read() must fail on an unprovisioned anchor. authenticate() must verify the
 * exact candidate digest/generation/scope against a trusted signature or MAC.
 * A successful advance must be durable before returning. */
typedef struct {
    void* context;
    bool (*read)(void*, const uint8_t scope[32], WeaveTrustAnchor*);
    bool (*authenticate)(void*, const uint8_t scope[32], const WeaveTrustAnchor*);
    bool (*advance)(void*, const uint8_t scope[32], const WeaveTrustAnchor* expected,
                    const WeaveTrustAnchor* next);
} WeaveTrustBackend;

/* Reads must match the committed state exactly. Future generations are not
 * accepted until committed. Caller must use the exact bytes it authenticated. */
WeaveTrustResult weave_trust_verify(const WeaveTrustBackend*, const uint8_t scope[32],
                                  const WeaveTrustAnchor* candidate);
/* Commit only AFTER the candidate bytes are durable and independently verified.
 * Must be called by an authorized privileged transaction coordinator. On a
 * conflict or I/O failure re-read the protected anchor before recovering. */
WeaveTrustResult weave_trust_commit(const WeaveTrustBackend*, const uint8_t scope[32],
                                  const WeaveTrustAnchor* candidate);

/* Exact ARMv7-M MPU region candidates. All four allocations must be owned
 * exclusively by the isolated task; code is RX, the other three regions XN.
 * This validates layout only: it does not allocate, switch privilege or program
 * the MPU. No DMA or syscall isolation follows from this check. */
typedef struct { uint32_t base; uint32_t size; } WeaveMpuRange;
typedef struct {
    WeaveMpuRange code, readonly, data, stack;
} WeaveMpuLayout;
/* arena is a trusted, exclusively reserved RAM range, not an FAP input. */
bool weave_mpu_layout_valid(const WeaveMpuLayout*, WeaveMpuRange arena);
/* Syscall buffer check: reject wraparound, zero length and cross-region access.
 * The privileged caller still must copy inputs once and prevent TOCTOU. */
bool weave_mpu_buffer_valid(const WeaveMpuLayout*, uint32_t address, size_t length, bool write);

/* ARMv7-M RBAR/RASR values for a future trusted context switch. This only
 * encodes four regions, it neither programs registers nor changes privilege.
 * occupied is the trusted mask of all static/reserved regions; no overlap in
 * register indices is allowed. The caller must also prove there are no other
 * enabled regions granting wider unprivileged access and mediate DMA. */
typedef struct { uint32_t rbar, rasr; } WeaveMpuRegionRegisters;
#define WEAVE_MPU_STACK_GUARD_SIZE 32U
#define WEAVE_MPU_TASK_REGION_COUNT 5U
bool weave_mpu_encode_layout(const WeaveMpuLayout*, WeaveMpuRange arena,
    unsigned first, unsigned region_count, uint32_t occupied,
    WeaveMpuRegionRegisters out[4]);
/* Four task regions plus a higher-priority privileged-read-only stack guard. */
bool weave_mpu_encode_task_layout(const WeaveMpuLayout*, WeaveMpuRange arena,
    unsigned first, unsigned region_count, uint32_t occupied,
    WeaveMpuRegionRegisters out[WEAVE_MPU_TASK_REGION_COUNT]);

/* STM32WB register programming only, internal privileged scheduler contract.
 * Install refuses existing user-accessible regions or occupied slots. Remove
 * only slots owned by the caller. Neither function changes thread privilege. */
bool weave_mpu_native_install(const WeaveMpuLayout*, WeaveMpuRange arena, unsigned first);
bool weave_mpu_native_remove(unsigned first);
/* Read back the four exact mappings; reject any other user-accessible slot. */
bool weave_mpu_native_matches(const WeaveMpuLayout*, WeaveMpuRange arena, unsigned first);

/* Experimental internal syscall message ABI for a future patched MPU port.
 * This is not the native SDK and does not install an SVC handler. A privileged
 * scheduler must pin the task, validate its arena and exclude DMA writers
 * throughout the call. The callbacks and layout are trusted kernel objects. */
#define WEAVE_MPU_CALL_SHA256 1U
#define WEAVE_MPU_CALL_HMAC_SHA256 2U
#define WEAVE_MPU_CALL_HKDF_SHA256 3U
#define WEAVE_MPU_CALL_CAPABILITIES 4U
#define WEAVE_MPU_CALL_DEFER_SUBMIT 5U
#define WEAVE_MPU_CALL_DEFER_POLL 6U
#define WEAVE_MPU_CALL_NET_HTTP 7U
#define WEAVE_MPU_CALL_NET_SOCKET 8U
#define WEAVE_MPU_CALL_NET_POLL 9U
#define WEAVE_MPU_CALL_NET_CANCEL 10U
#define WEAVE_MPU_CALL_LOCAL_FIRST 11U
#define WEAVE_MPU_LOCAL_GROUPS 6U
#define WEAVE_MPU_CALL_LOCAL_LAST (WEAVE_MPU_CALL_LOCAL_FIRST+3U*WEAVE_MPU_LOCAL_GROUPS-1U)
#define WEAVE_MPU_LOCAL_COMMAND_SIZE 256U
#define WEAVE_MPU_LOCAL_REPLY_SIZE 64U
#define WEAVE_MPU_NET_REQUEST_SIZE 256U
#define WEAVE_MPU_NET_REPLY_SIZE 64U
#define WEAVE_MPU_NET_MAX_RESPONSE 512U
#define WEAVE_MPU_DEFER_NETWORK_STATUS 1U
#define WEAVE_MPU_DEFER_IDLE 0U
#define WEAVE_MPU_DEFER_PENDING 1U
#define WEAVE_MPU_DEFER_DONE 2U
#define WEAVE_MPU_DEFER_FAILED 3U
#define WEAVE_MPU_DEFER_REPLY_SIZE 8U
#define WEAVE_MPU_CAP_SHA256 (UINT32_C(1) << 0)
#define WEAVE_MPU_CAP_HMAC_SHA256 (UINT32_C(1) << 1)
#define WEAVE_MPU_CAP_HKDF_SHA256 (UINT32_C(1) << 2)
#define WEAVE_MPU_CAP_NETWORK_STATUS (UINT32_C(1) << 3)
#define WEAVE_MPU_CAP_HTTP (UINT32_C(1) << 4)
#define WEAVE_MPU_CAP_SOCKET (UINT32_C(1) << 5)
#define WEAVE_MPU_CAP_NETWORK_IO (WEAVE_MPU_CAP_HTTP | WEAVE_MPU_CAP_SOCKET)
#define WEAVE_MPU_CAP_CRYPTO (UINT32_C(1)<<6)
#define WEAVE_MPU_CAP_VAULT (UINT32_C(1)<<7)
#define WEAVE_MPU_CAP_KEYSTORE (UINT32_C(1)<<8)
#define WEAVE_MPU_CAP_USB (UINT32_C(1)<<9)
#define WEAVE_MPU_CAP_BLE (UINT32_C(1)<<10)
#define WEAVE_MPU_CAP_NFC (UINT32_C(1)<<11)
#define WEAVE_MPU_CAP_LOCAL (UINT32_C(0xfc0))
#define WEAVE_MPU_CAP_ALL (WEAVE_MPU_CAP_LOCAL | WEAVE_MPU_CAP_NETWORK_IO | WEAVE_MPU_CAP_SHA256 | WEAVE_MPU_CAP_HMAC_SHA256 | WEAVE_MPU_CAP_HKDF_SHA256 | WEAVE_MPU_CAP_NETWORK_STATUS)
#define WEAVE_MPU_CALL_MAX_INPUT 256U
typedef struct {
    uint32_t operation, input, input_size, output, output_size;
} WeaveMpuCall;
typedef struct {
    void* context;
    bool (*copy_from)(void*, uint32_t, void*, size_t);
    bool (*copy_to)(void*, uint32_t, const void*, size_t);
    bool (*sha256)(const uint8_t*, size_t, uint8_t[32]);
    /* Kernel-owned signed grants, not read from the application's arena. */
    uint32_t capabilities;
    bool (*hmac)(const uint8_t*, size_t, const uint8_t*, size_t, uint8_t[32]);
    bool (*hkdf)(const uint8_t*, size_t, const uint8_t*, size_t,
                 const uint8_t*, size_t, uint8_t*, size_t);
    /* Trusted, bounded mailbox operations; never call a blocking API here. */
    bool (*deferred)(uint32_t operation, const uint8_t* input, uint8_t* output);
} WeaveMpuCallBackend;
bool weave_mpu_dispatch_call(const WeaveMpuLayout*, WeaveMpuRange arena,
    uint32_t request, const WeaveMpuCallBackend*);
