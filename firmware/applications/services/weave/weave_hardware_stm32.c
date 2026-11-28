/* Native hardware primitives, intentionally not exposed to FAPs. The existing
 * scheduler is privileged. These routines are not a security capability claim. */
#include "weave_otp_anchor.h"
#include <stm32wbxx.h>

WeaveTrustResult weave_otp_anchor_read_hardware(uint32_t offset, size_t size,
    const uint8_t scope[32], const uint8_t root_key[32], WeaveTrustAnchor* out) {
    if(!out) return WeaveTrustInvalid;
    *out = (WeaveTrustAnchor){0};
    const uint32_t total = OTP_AREA_END_ADDR - OTP_AREA_BASE + 1U;
    if((offset & 7U) || !size || offset >= total || size > total-offset ||
       size % WEAVE_OTP_ANCHOR_RECORD_SIZE) return WeaveTrustInvalid;
    return weave_otp_anchor_scan((const volatile uint8_t*)(uintptr_t)(OTP_AREA_BASE+offset),
                                size, scope, root_key, out);
}

/* All five slots must be reserved by the trusted scheduler. Existing static
 * regions must not grant ANY unprivileged access. Caller owns a disjoint SRAM1
 * arena. Call only from a masked privileged handler, before exception return.
 * Does not change CONTROL or install a task/exception handler. */
static bool masked_handler(void) {
    return __get_IPSR() != 0U && __get_PRIMASK() != 0U;
}
static unsigned regions(void) {
    return (MPU->TYPE & MPU_TYPE_DREGION_Msk) >> MPU_TYPE_DREGION_Pos;
}
static void clear_slots(unsigned first) {
    for(unsigned i=0;i<WEAVE_MPU_TASK_REGION_COUNT;++i) {
        MPU->RNR=first+i;
        MPU->RASR=0U;
    }
    __DSB(); __ISB();
}
bool weave_mpu_native_install(const WeaveMpuLayout* layout, WeaveMpuRange arena,
                             unsigned first) {
    if(!masked_handler() || arena.base < SRAM1_BASE ||
       (uint64_t)arena.base+arena.size > (uint64_t)SRAM1_BASE+SRAM1_SIZE ||
       (MPU->CTRL & (MPU_CTRL_ENABLE_Msk | MPU_CTRL_PRIVDEFENA_Msk)) !=
       (MPU_CTRL_ENABLE_Msk | MPU_CTRL_PRIVDEFENA_Msk)) return false;
    const unsigned count=regions();
    /* Slots 0..2 belong to the existing Furi guards. */
    if(count < 8U || count > 16U || first < 3U || first > count-WEAVE_MPU_TASK_REGION_COUNT) return false;
    const uint32_t saved=MPU->RNR;
    uint32_t occupied=0;
    bool valid=true;
    for(unsigned i=0;i<count;++i) {
        MPU->RNR=i;
        const uint32_t r=MPU->RASR;
        if(!(r & MPU_RASR_ENABLE_Msk)) continue;
        occupied |= UINT32_C(1)<<i;
        const uint32_t ap=(r & MPU_RASR_AP_Msk)>>MPU_RASR_AP_Pos;
        /* AP=0 no access; AP=1 privileged RW; AP=5 privileged RO. */
        if(ap!=0U && ap!=1U && ap!=5U) valid=false;
    }
    WeaveMpuRegionRegisters encoded[WEAVE_MPU_TASK_REGION_COUNT];
    valid=valid && weave_mpu_encode_task_layout(layout,arena,first,count,occupied,encoded);
    if(valid) {
        __DSB();
        for(unsigned i=0;i<WEAVE_MPU_TASK_REGION_COUNT;++i) {
            MPU->RNR=first+i;
            MPU->RBAR=encoded[i].rbar;
            MPU->RASR=encoded[i].rasr;
        }
        __DSB(); __ISB();
        for(unsigned i=0;i<WEAVE_MPU_TASK_REGION_COUNT;++i) {
            MPU->RNR=first+i;
            if((MPU->RBAR & ~UINT32_C(31)) != (encoded[i].rbar & ~UINT32_C(31)) ||
                MPU->RASR != encoded[i].rasr) valid=false;
        }
        if(!valid) clear_slots(first);
    }
    MPU->RNR=saved;
    __DSB(); __ISB();
    return valid;
}
bool weave_mpu_native_remove(unsigned first) {
    const unsigned count=regions();
    if(!masked_handler() || count<8U || count>16U || first<3U || first>count-WEAVE_MPU_TASK_REGION_COUNT)
        return false;
    const uint32_t saved=MPU->RNR;
    clear_slots(first);
    MPU->RNR=saved;
    __DSB(); __ISB();
    return true;
}

bool weave_mpu_native_matches(const WeaveMpuLayout* layout, WeaveMpuRange arena,
                             unsigned first) {
    if(!masked_handler() || arena.base < SRAM1_BASE ||
       (uint64_t)arena.base+arena.size > (uint64_t)SRAM1_BASE+SRAM1_SIZE ||
       (MPU->CTRL & (MPU_CTRL_ENABLE_Msk | MPU_CTRL_PRIVDEFENA_Msk)) !=
       (MPU_CTRL_ENABLE_Msk | MPU_CTRL_PRIVDEFENA_Msk)) return false;
    const unsigned count=regions();
    if(count<8U || count>16U || first<3U || first>count-WEAVE_MPU_TASK_REGION_COUNT) return false;
    WeaveMpuRegionRegisters expected[WEAVE_MPU_TASK_REGION_COUNT];
    if(!weave_mpu_encode_task_layout(layout,arena,first,count,0,expected)) return false;
    const uint32_t saved=MPU->RNR;
    bool valid=true;
    for(unsigned i=0;i<count;++i) {
        MPU->RNR=i;
        const uint32_t r=MPU->RASR;
        if(i>=first && i<first+WEAVE_MPU_TASK_REGION_COUNT) {
            if(r!=expected[i-first].rasr ||
               (MPU->RBAR & ~UINT32_C(31))!=(expected[i-first].rbar & ~UINT32_C(31)))
                valid=false;
        } else if(r & MPU_RASR_ENABLE_Msk) {
            const uint32_t ap=(r & MPU_RASR_AP_Msk)>>MPU_RASR_AP_Pos;
            if(ap!=0U && ap!=1U && ap!=5U) valid=false;
        }
    }
    MPU->RNR=saved;
    __DSB(); __ISB();
    return valid;
}

/* No default addresses or keys: require a separately approved provisioning
 * profile supplied by the build owner. A root embedded in replaceable firmware
 * is NOT an immutable root and does not defeat ROM DFU or debug access. */
#ifdef WEAVE_OTP_PROVISIONING_ENABLED
#if !defined(WEAVE_BOOT_OTP_OFFSET) || !defined(WEAVE_BOOT_OTP_SIZE) || \
    !defined(WEAVE_BOOT_OTP_ROOT_KEY) || !defined(WEAVE_BOOT_OTP_SCOPE)
#error "Explicit OTP provisioning window, root key and scope required"
#endif
_Static_assert(WEAVE_BOOT_OTP_OFFSET >= 128U && !(WEAVE_BOOT_OTP_OFFSET & 7U), "OTP window alignment/factory reserve");
_Static_assert(WEAVE_BOOT_OTP_SIZE >= WEAVE_OTP_ANCHOR_RECORD_SIZE &&
    WEAVE_BOOT_OTP_SIZE % WEAVE_OTP_ANCHOR_RECORD_SIZE == 0U &&
    WEAVE_BOOT_OTP_OFFSET + WEAVE_BOOT_OTP_SIZE <= 1024U, "OTP window bounds");
static const uint8_t otp_root[32] = WEAVE_BOOT_OTP_ROOT_KEY;
static const uint8_t otp_scope[32] = WEAVE_BOOT_OTP_SCOPE;
static const volatile uint8_t* const otp_window =
    (const volatile uint8_t*)(uintptr_t)(OTP_AREA_BASE + WEAVE_BOOT_OTP_OFFSET);
#endif

#ifdef WEAVE_OTP_PROVISIONING_ENABLED
/* Private HAL entry point. Never exported to the FAP symbol table. */
extern bool furi_hal_flash_program_weave_otp_word(size_t address, uint64_t word);
static bool otp_program_word(void* context, size_t offset, uint64_t word) {
    (void)context;
    if((offset & 7U) || offset > WEAVE_BOOT_OTP_SIZE - 8U) return false;
    return furi_hal_flash_program_weave_otp_word(OTP_AREA_BASE + WEAVE_BOOT_OTP_OFFSET + offset, word);
}
WeaveTrustResult weave_otp_anchor_advance_hardware(const WeaveTrustAnchor* expected,
    const uint8_t candidate[WEAVE_OTP_ANCHOR_RECORD_SIZE], WeaveTrustAnchor* out) {
    /* The trusted provisioning coordinator must serialize calls and ensure the
     * candidate bytes are durable before committing the irreversible anchor. */
    if(__get_IPSR() || (__get_CONTROL() & CONTROL_nPRIV_Msk)) return WeaveTrustRejected;
    return weave_otp_anchor_advance(otp_window, WEAVE_BOOT_OTP_SIZE, otp_scope,
        otp_root, expected, candidate, otp_program_word, NULL, out);
}
#endif

