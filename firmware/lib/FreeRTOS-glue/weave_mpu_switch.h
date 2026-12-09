#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Private port ABI, for a prepared restricted task only. The regular FAP ABI
 * is not compatible with this path. The descriptor is privileged memory. */
typedef struct {
    uint32_t stack_base, stack_size, code_base, code_size;
} WeavePortBounds;

/* Validate before PendSV writes any software-saved registers to the PSP.
 * This profile intentionally permits only basic, non-FPU exception frames. */
static inline bool weave_port_frame_range(WeavePortBounds b, uint32_t psp,
                                          uint32_t exc_return) {
    const uint64_t end = (uint64_t)b.stack_base + b.stack_size;
    return exc_return == UINT32_C(0xfffffffd) && !(psp & 7U) &&
           b.stack_size >= 68U && end <= (UINT64_C(1) << 32) &&
           (uint64_t)psp >= (uint64_t)b.stack_base + 32U + 36U &&
           (uint64_t)psp + 32U <= end;
}
static inline bool weave_port_frame_contents(WeavePortBounds b, uint32_t psp,
                                             uint32_t pc, uint32_t xpsr) {
    return (xpsr & (1U << 24)) && !(xpsr & 0x1ffU) && !(pc & 1U) &&
           pc >= b.code_base && (uint64_t)pc + 2U <= (uint64_t)b.code_base + b.code_size &&
           (!(xpsr & (1U << 9)) || (uint64_t)psp + 36U <= (uint64_t)b.stack_base + b.stack_size);
}

#ifdef WEAVE_EXPERIMENTAL_MPU_TASKS
/* Called by the privileged application owner while scheduling is suspended.
 * No native FAP may use this interface. No DMA exclusion is implied. */
typedef struct {
    void* task;
    WeavePortBounds bounds;
    bool (*install)(bool quarantined);
    bool (*remove)(void);
    uint32_t quarantine_pc; /* Kernel-installed Thumb B . in the RX region. */
} WeavePortMpuTask;
bool weave_port_mpu_register(const WeavePortMpuTask* task);
bool weave_port_mpu_unregister(void* task);
/* Owner-only status; never stored in the writable application arena. */
bool weave_port_mpu_faulted(void* task);
/* Masked MemManage entry: returns a new PSP, or zero for a fatal fault. */
uint32_t weave_port_mpu_memmanage(uint32_t exc_return, uint32_t control);
#endif
