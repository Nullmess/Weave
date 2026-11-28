#pragma once
#include "weave_hardware_policy.h"

/* Internal preparation for isolated tasks. The arena must be exclusive,
 * kernel-owned and wiped before use. No memory is allocated by this planner. */
bool weave_mpu_plan_layout(WeaveMpuRange arena, const uint32_t bytes[4], WeaveMpuLayout* out);

/* Reserved for the Weave message gateway, not a FreeRTOS syscall number.
 * Basic and extended PSP Thread-mode exception frames are recognized. */
#define WEAVE_MPU_SVC_NUMBER 127U
#define WEAVE_MPU_EXC_RETURN_THREAD_PSP UINT32_C(0xfffffffd)
#define WEAVE_MPU_EXC_RETURN_THREAD_PSP_FPU UINT32_C(0xffffffed)

typedef struct {
    uint32_t exc_return, control, frame_address;
} WeaveMpuSvcContext;

/* Called by a future trusted handler, with the current task pinned, DMA writers
 * excluded, and a trusted backend capable of reading its code region. Returns
 * true only on a successful dispatch. Never modifies the stacked registers;
 * a future handler must separately validate its return frame before updating it. */
bool weave_mpu_svc_dispatch(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    const WeaveMpuSvcContext* context, const WeaveMpuCallBackend* backend);

typedef enum {
    WeaveMpuSvcInvalidFrame,
    WeaveMpuSvcRejected,
    WeaveMpuSvcCompleted,
} WeaveMpuSvcResult;
/* Same checks as dispatch, with a scalar success (1) or failure (0) returned
 * in the validated stacked R0 only. Invalid frames are never written. A
 * trusted exception handler must not resume an InvalidFrame result. */
WeaveMpuSvcResult weave_mpu_svc_complete(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    const WeaveMpuSvcContext* context, const WeaveMpuCallBackend* backend);

/* Native adapter; must run in the masked SVC handler for the current task.
 * The scheduler must provide the actual exception-entry CONTROL and EXC_RETURN,
 * and prove exclusive memory ownership and DMA exclusion. */
WeaveMpuSvcResult weave_mpu_svc_dispatch_native(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    const WeaveMpuSvcContext* context, uint32_t capabilities);

/* Bind the native SVC gateway for this scheduler switch only. The caller
 * must run in masked PendSV, after installing the exact incoming task MPU
 * mappings. The port revokes the binding at each subsequent task switch.
 * This does not allocate a task, change CONTROL, or remove MPU mappings. */
bool weave_mpu_svc_bind_current(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    unsigned first, uint32_t capabilities);
