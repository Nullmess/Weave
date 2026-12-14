#include "weave_mpu_switch.h"

#ifdef WEAVE_EXPERIMENTAL_MPU_TASKS
#include <FreeRTOS.h>
#include <task.h>
#include <core/check.h>
#include <stm32wbxx.h>
#include "weave_svc_router.h"

/* Profil tâche restreinte unique, descriptor kernel-owned */
static WeavePortMpuTask restricted;
static bool mapped;
static volatile bool faulted;

static bool privileged_owner(void) {
    return !__get_IPSR() && !(__get_CONTROL() & CONTROL_nPRIV_Msk) &&
           xTaskGetSchedulerState() == taskSCHEDULER_SUSPENDED;
}
bool weave_port_mpu_register(const WeavePortMpuTask* task) {
    if(!privileged_owner() || restricted.task || !task || !task->task ||
       task->task == xTaskGetCurrentTaskHandle() || !task->install || !task->remove ||
       task->bounds.stack_size < 128U || (task->bounds.stack_base & 31U) ||
       (task->bounds.stack_size & 31U) || (task->bounds.code_base & 1U) ||
       ((uint64_t)task->bounds.stack_base < (uint64_t)task->bounds.code_base + task->bounds.code_size &&
        (uint64_t)task->bounds.code_base < (uint64_t)task->bounds.stack_base + task->bounds.stack_size) ||
       task->bounds.code_size < 2U || (task->quarantine_pc & 1U) ||
       task->quarantine_pc < task->bounds.code_base ||
       (uint64_t)task->quarantine_pc + 2U > (uint64_t)task->bounds.code_base + task->bounds.code_size ||
       (uint64_t)task->bounds.stack_base + task->bounds.stack_size > (UINT64_C(1)<<32) ||
       (uint64_t)task->bounds.code_base + task->bounds.code_size > (UINT64_C(1)<<32)) return false;
    if(*(const uint16_t*)(uintptr_t)task->quarantine_pc != UINT16_C(0xe7fe)) return false;
    faulted = false;
    restricted = *task;
    return true;
}
bool weave_port_mpu_unregister(void* task) {
    if(!privileged_owner() || !task || task != restricted.task || mapped) return false;
    restricted = (WeavePortMpuTask){0};
    faulted = false;
    return true;
}
bool weave_port_mpu_faulted(void* task) {
    return !__get_IPSR() && !(__get_CONTROL() & CONTROL_nPRIV_Msk) &&
           task && task == restricted.task && faulted;
}

/* Jette la frame interrompue, remplacement dans la stack de confiance */
static uint32_t quarantine(void) {
    const uint64_t end = (uint64_t)restricted.bounds.stack_base + restricted.bounds.stack_size;
    const uint32_t psp = (uint32_t)(end - 40U);
    uint32_t* frame = (uint32_t*)(uintptr_t)psp;
    for(unsigned i=0; i<8; ++i) frame[i]=0;
    frame[6]=restricted.quarantine_pc;
    frame[7]=UINT32_C(1)<<24;
    faulted=true;
    __DSB(); __ISB();
    return psp;
}

__attribute__((used,noinline)) uint32_t weave_port_mpu_memmanage(uint32_t exc_return, uint32_t control) {
    if(__get_IPSR()!=4U || !__get_PRIMASK() || !mapped || !restricted.task || faulted ||
       xTaskGetCurrentTaskHandle()!=restricted.task || exc_return!=UINT32_C(0xfffffffd) ||
       !(control & CONTROL_nPRIV_Msk) || (control & CONTROL_FPCA_Msk)) return 0;
    const uint32_t status=SCB->CFSR;
    /* IACCVIOL, DACCVIOL, MSTKERR, MMARVALID seulement, autres fautes fatales */
    if(!(status & 0x13U) || (status & ~0x93U)) return 0;
    const uint32_t psp=quarantine();
    SCB->CFSR=status; /* Write-one-to-clear, pas de read-modify-write */
    SCB->ICSR=SCB_ICSR_PENDSVSET_Msk;
    __DSB(); __ISB();
    return psp;
}

static bool frame_ok(uint32_t psp, uint32_t exc_return) {
    if(!weave_port_frame_range(restricted.bounds, psp, exc_return)) return false;
    const uint32_t* f = (const uint32_t*)(uintptr_t)psp;
    return (!faulted || f[6]==restricted.quarantine_pc) &&
           weave_port_frame_contents(restricted.bounds, psp, f[6], f[7]);
}

/* Avant save, vérifie la frame sortante sans écriture vers adresses user */
__attribute__((used,noinline)) uint32_t weave_port_mpu_before_save(uint32_t psp,
        uint32_t exc_return, uint32_t control, void* task) {
    if(__get_IPSR()!=14U || !__get_PRIMASK()) furi_crash("MPU switch context");
    const bool user = restricted.task && task == restricted.task;
    if(user != mapped || user != !!(control & CONTROL_nPRIV_Msk) ||
       (user && ((control & CONTROL_FPCA_Msk) || exc_return!=UINT32_C(0xfffffffd))))
        furi_crash("MPU outgoing frame");
    if(user && !frame_ok(psp, exc_return)) {
        if(faulted) furi_crash("MPU quarantine frame");
        return quarantine();
    }
    return psp;
}

/* Appelé après vTaskSwitchContext, révoque mappings et callback syscall */
__attribute__((used,noinline)) uint32_t weave_port_mpu_after_select(void* task, uint32_t sp) {
    if(__get_IPSR()!=14U || !__get_PRIMASK()) furi_crash("MPU switch context");
    weave_port_svc_switch();
    if(mapped) {
        if(!restricted.remove()) furi_crash("MPU remove");
        mapped = false;
    }
    const bool user = restricted.task && task == restricted.task;
    if(user) {
        if(sp > UINT32_MAX-36U || !weave_port_frame_range(restricted.bounds,sp+36U,0xfffffffdU) ||
           !frame_ok(sp+36U, ((const uint32_t*)(uintptr_t)sp)[8]) || !restricted.install(faulted))
            furi_crash("MPU incoming frame");
        mapped = true;
    }
    /* Profil restreint, instructions FPU privilégiées seulement */
    const uint32_t cp_mask = 0xfU << 20;
    SCB->CPACR = (SCB->CPACR & ~cp_mask) | ((user ? 5U : 15U) << 20);
    __DSB(); __ISB();
    return user ? 1U : 0U;
}

/* Layout ARM_CM4F FreeRTOS 10.6.2, hooks sur MSP, ne jamais patcher kernel */
#if defined(__arm__) || defined(__thumb__)
__attribute__((naked,used)) void PendSV_Handler(void) {
    __asm volatile(
        "cpsid i\n"
        "mrs r0, psp\n"
        "isb\n"
        "mov r1, lr\n"
        "mrs r2, control\n"
        "ldr r3, =pxCurrentTCB\n"
        "ldr r3, [r3]\n"
        "push {r4, lr}\n"
        "bl weave_port_mpu_before_save\n"
        "pop {r4, lr}\n"
        "ldr r3, =pxCurrentTCB\n"
        "ldr r2, [r3]\n"
        "tst lr, #0x10\n"
        "it eq\n"
        "vstmdbeq r0!, {s16-s31}\n"
        "stmdb r0!, {r4-r11, lr}\n"
        "str r0, [r2]\n"
        "bl vTaskSwitchContext\n"
        "ldr r3, =pxCurrentTCB\n"
        "ldr r0, [r3]\n"
        "ldr r1, [r0]\n"
        "bl weave_port_mpu_after_select\n"
        "mrs r2, control\n"
        "bic r2, r2, #1\n"
        "orr r2, r2, r0\n"
        "msr control, r2\n"
        "isb\n"
        "ldr r3, =pxCurrentTCB\n"
        "ldr r1, [r3]\n"
        "ldr r0, [r1]\n"
        "ldmia r0!, {r4-r11, lr}\n"
        "tst lr, #0x10\n"
        "it eq\n"
        "vldmiaeq r0!, {s16-s31}\n"
        "msr psp, r0\n"
        "dsb\n"
        "isb\n"
        "cpsie i\n"
        "bx lr\n");
}
#endif
#endif
