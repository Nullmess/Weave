#include "weave_mpu_context.h"
#include "weave_security.h"
#ifdef WEAVE_RESTRICTED_FAP
#include "weave_deferred.h"
#define WEAVE_DEFERRED_BACKEND weave_deferred_svc
#else
#define WEAVE_DEFERRED_BACKEND NULL
#endif
#include <weave_svc_router.h>
#include <weave_dma_guard_i.h>
#include <stm32wbxx.h>
#include <mbedtls/sha256.h>
#include <string.h>

static bool native_read(void* context, uint32_t address, void* out, size_t size) {
    (void)context;
    memcpy(out, (const void*)(uintptr_t)address, size);
    return true;
}
static bool native_write(void* context, uint32_t address, const void* in, size_t size) {
    (void)context;
    memcpy((void*)(uintptr_t)address, in, size);
    return true;
}
static bool native_sha256(const uint8_t* in, size_t size, uint8_t out[32]) {
    return mbedtls_sha256(in, size, out, 0) == 0;
}
WeaveMpuSvcResult weave_mpu_svc_dispatch_native(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    const WeaveMpuSvcContext* context, uint32_t capabilities) {
    /* SVC exception number is 11. Do not accept calls from other handlers. */
    if(!context || __get_IPSR() != 11U || !__get_PRIMASK() ||
       context->frame_address != __get_PSP() || !(__get_CONTROL() & CONTROL_nPRIV_Msk) ||
       arena.base < SRAM1_BASE || (uint64_t)arena.base + arena.size >
       (uint64_t)SRAM1_BASE + SRAM1_SIZE || !weave_dma_guard_valid(arena.base,arena.size)) return WeaveMpuSvcInvalidFrame;
    /* Lazy FPU stacking must be resolved by the trusted exception entry
     * before invoking C code that may use floating-point registers. */
    if(FPU->FPCCR & FPU_FPCCR_LSPACT_Msk) return WeaveMpuSvcInvalidFrame;
    const WeaveMpuCallBackend backend = {NULL, native_read, native_write, native_sha256,
        capabilities, weave_security_hmac_sha256, weave_security_hkdf_sha256, WEAVE_DEFERRED_BACKEND};
    return weave_mpu_svc_complete(layout, arena, context, &backend);
}

/* Private snapshot, never a pointer into the application's memory. The
 * scheduler is responsible for mapping/unmapping and for exclusive ownership. */
static WeaveMpuLayout active_layout;
static WeaveMpuRange active_arena;
static unsigned active_first;
static uint32_t active_capabilities;

static bool dispatch_current(uint32_t exc_return, uint32_t control, uint32_t psp) {
    if(!weave_mpu_native_matches(&active_layout,active_arena,active_first)) return false;
    const WeaveMpuSvcContext context={exc_return,control,psp};
    return weave_mpu_svc_dispatch_native(&active_layout,active_arena,&context,active_capabilities)!=WeaveMpuSvcInvalidFrame;
}

bool weave_mpu_svc_bind_current(const WeaveMpuLayout* layout, WeaveMpuRange arena,
                                unsigned first, uint32_t capabilities) {
    if(__get_IPSR()!=14U || !__get_PRIMASK() || !layout || (capabilities & ~WEAVE_MPU_CAP_ALL) || !weave_dma_guard_valid(arena.base,arena.size) ||
       !weave_mpu_native_matches(layout,arena,first) ||
       !weave_port_svc_set_dispatch(dispatch_current)) return false;
    active_layout=*layout;
    active_arena=arena;
    active_first=first;
    active_capabilities=capabilities;
    return true;
}
