#include "weave_svc_router.h"
#include <stm32wbxx.h>
#include <stm32wb55_linker.h>
#include <core/check.h>
#include <stddef.h>

static WeaveSvcPhase phase;
static WeaveSvcDispatch user_dispatch;

/* Appelé au 1er traceTASK_SWITCHED_IN, pas réarmable ensuite */
void weave_port_svc_switch(void) {
    const uint32_t exception = __get_IPSR();
    if(!exception && !(__get_CONTROL() & CONTROL_nPRIV_Msk) && phase == WeaveSvcCold)
        phase = WeaveSvcArmed;
    else if(exception == 14U)
        user_dispatch = NULL;
}

bool weave_port_svc_set_dispatch(WeaveSvcDispatch dispatch) {
    if(__get_IPSR() != 14U || !__get_PRIMASK() || !dispatch ||
       phase != WeaveSvcRunning || user_dispatch) return false;
    user_dispatch = dispatch;
    return true;
}

static bool bootstrap_instruction(uint32_t msp) {
    /* Seule frame MSP initiale inspectée, valider bornes avant lecture PC et SVC #0 */
    const uintptr_t end = (uintptr_t)&_stack_end;
    const uintptr_t start = end - (uintptr_t)&_stack_size;
    if((msp & 7U) || msp < start || (uint64_t)msp + 32U > end) return false;
    const uint32_t* frame = (const uint32_t*)(uintptr_t)msp;
    const uint32_t pc = frame[6], xpsr = frame[7];
    if(!(xpsr & (1U << 24)) || (xpsr & 0x1ffU) || (pc & 1U) || pc < 2U) return false;
    if((xpsr & (1U << 9)) && (uint64_t)msp + 36U > end) return false;
    /* Flash fw et RAM updater supportés, PC en mémoire exécutable seulement */
    extern const char _etext;
    const uintptr_t text_end = (uintptr_t)&_etext;
    const uintptr_t text_start = text_end >= FLASH_BASE && text_end < FLASH_BASE + 0x100000U ?
        FLASH_BASE : SRAM1_BASE;
    if(pc - 2U < text_start || pc > text_end) return false;
    return *(const uint16_t*)(uintptr_t)(pc - 2U) == UINT16_C(0xdf00);
}

/* Appelé depuis vector naked, renvoie 1 pour tail-call bootstrap, 0 sinon */
__attribute__((used, noinline)) uint32_t weave_port_svc_route_native(
    uint32_t control, uint32_t exc_return, uint32_t psp, uint32_t msp) {
    if(__get_IPSR() != 11U || !__get_PRIMASK()) furi_crash("SVC context");
    const bool boot = phase == WeaveSvcArmed && exc_return == UINT32_C(0xfffffff9) &&
                      !(control & CONTROL_nPRIV_Msk) && bootstrap_instruction(msp);
    const WeaveSvcRoute route = weave_svc_route(&phase, exc_return, control, boot);
    if(route == WeaveSvcStart) return 1U;
    if(route == WeaveSvcUser && user_dispatch && user_dispatch(exc_return, control, psp)) return 0U;
    furi_crash("Invalid SVC");
}

/* Ne pas patcher FreeRTOS, SVC renommé dans FreeRTOSConfig.h */
#if defined(__arm__) || defined(__thumb__)
__attribute__((naked, used)) void SVC_Handler(void) {
    __asm volatile(
        "mrs r0, control\n"
        "mov r1, lr\n"
        "mrs r2, psp\n"
        "mrs r3, msp\n"
        "push {r4, lr}\n"
        "mrs r4, primask\n"
        "cpsid i\n"
        "bl weave_port_svc_route_native\n"
        "msr primask, r4\n"
        "pop {r4, lr}\n"
        "cmp r0, #1\n"
        "beq 1f\n"
        "bx lr\n"
        "1: b.w weave_port_start_svc\n");
}
#endif
