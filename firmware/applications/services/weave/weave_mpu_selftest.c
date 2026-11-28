/* Opt-in target smoke test. Only built for the experimental restricted port.
 * This executes firmware-owned code, not an arbitrary ELF or native FAP. */
#ifdef WEAVE_EXPERIMENTAL_MPU_TASKS
#include "weave_mpu_arena.h"
#include "weave_mpu_context.h"
#include <weave_mpu_switch.h>
#include <weave_dma_guard_i.h>
#include <FreeRTOS.h>
#include <task.h>
#include <core/check.h>
#include <string.h>
#include <stddef.h>
#include <stm32wbxx.h>

static WeaveMpuArena arena;
static StaticTask_t tcb;
static bool busy;
#define FIRST_MPU_SLOT 3U

static bool install(bool quarantined) {
    if(!weave_dma_guard_valid(arena.range.base,arena.range.size) || !weave_mpu_native_install(&arena.layout,arena.range,FIRST_MPU_SLOT)) return false;
    if(quarantined) return true;
    if(weave_mpu_svc_bind_current(&arena.layout,arena.range,FIRST_MPU_SLOT,WEAVE_MPU_CAP_SHA256)) return true;
    (void)weave_mpu_native_remove(FIRST_MPU_SLOT);
    return false;
}
static bool remove_mapping(void) {
    return weave_mpu_native_remove(FIRST_MPU_SLOT);
}

typedef struct {
    WeaveMpuCall call;
    volatile uint32_t completed;
    uint8_t input[3], output[32];
} SmokeData;
_Static_assert(offsetof(SmokeData,completed)==20U,"Smoke code ABI");

/* Thumb: mov r4,r0; svc #127; str r0,[r4,#20]; b .
 * The trusted owner deletes the non-returning test task after observing the
 * result or timeout. No kernel function address is exposed to user code. */
static const uint16_t code[] = {0x4604U,0xdf7fU,0x6160U,0xe7feU};
/* movs r0,#0; ldr r1,[r0]; b . : exercise the real MemManage vector. */
static const uint16_t fault_code[] = {0x2000U,0x6801U,0xe7feU};
static const uint8_t abc_digest[32] = {
    0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
    0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad,
};

static bool run_smoke(bool trigger_fault) {
    bool success=false, leased=false;
    const uint16_t* payload=trigger_fault?fault_code:code;
    const size_t payload_size=trigger_fault?sizeof(fault_code):sizeof(code);
    const uint32_t sizes[4]={payload_size,0,sizeof(SmokeData),512U};
    if(!weave_mpu_arena_alloc(&arena,sizes,2048U)) goto done;
    SmokeData* data=(SmokeData*)(uintptr_t)arena.layout.data.base;
    memcpy((void*)(uintptr_t)arena.layout.code.base,payload,payload_size);
    data->call=(WeaveMpuCall){WEAVE_MPU_CALL_SHA256,
        (uint32_t)(uintptr_t)data->input,sizeof(data->input),
        (uint32_t)(uintptr_t)data->output,sizeof(data->output)};
    memcpy(data->input,"abc",sizeof(data->input));
    data->completed=UINT32_MAX;
    __DSB(); __ISB();
    vTaskSuspendAll();
    leased=weave_dma_guard_acquire(arena.range.base,arena.range.size);
    if(!leased) { (void)xTaskResumeAll(); goto done; }
    TaskHandle_t task=xTaskCreateStatic(
        (TaskFunction_t)(uintptr_t)(arena.layout.code.base|1U),"MpuSmoke",
        arena.layout.stack.size/sizeof(StackType_t),data,tskIDLE_PRIORITY+1U,
        (StackType_t*)(uintptr_t)arena.layout.stack.base,&tcb);
    if(!task) { (void)xTaskResumeAll(); goto done; }
    const WeavePortMpuTask descriptor={task,
        {arena.layout.stack.base,arena.layout.stack.size,arena.layout.code.base,arena.layout.code.size},
        install,remove_mapping,arena.layout.code.base+payload_size-2U};
    if(!weave_port_mpu_register(&descriptor)) {
        vTaskDelete(task); (void)xTaskResumeAll(); goto done;
    }
    (void)xTaskResumeAll();
    const TickType_t start=xTaskGetTickCount();
    const TickType_t timeout=pdMS_TO_TICKS(250U);
    while(!weave_port_mpu_faulted(task) && data->completed==UINT32_MAX && (TickType_t)(xTaskGetTickCount()-start)<timeout)
        vTaskDelay(1U);
    /* Owner runs privileged; its own switch must have removed the user map. */
    vTaskSuspendAll();
    const bool memory_fault=weave_port_mpu_faulted(task);
    if(!weave_port_mpu_unregister(task)) furi_crash("MPU smoke teardown");
    vTaskDelete(task);
    (void)xTaskResumeAll();
    __DMB();
    success=trigger_fault ? memory_fault && data->completed==UINT32_MAX :
        !memory_fault && data->completed==1U && !memcmp(data->output,abc_digest,sizeof(abc_digest));
done:
    if(leased && !weave_dma_guard_release(arena.range.base,arena.range.size)) furi_crash("DMA lease");
    weave_mpu_arena_free(&arena);
    return success;
}

bool weave_mpu_selftest(void) {
    if(__get_IPSR() || (__get_CONTROL() & CONTROL_nPRIV_Msk) ||
       xTaskGetSchedulerState()!=taskSCHEDULER_RUNNING ||
       uxTaskPriorityGet(NULL)<=tskIDLE_PRIORITY+1U) return false;
    vTaskSuspendAll();
    if(busy) { (void)xTaskResumeAll(); return false; }
    busy=true;
    (void)xTaskResumeAll();
    /* Successful syscall, deliberate MPU violation, then a new successful
     * task: the last run proves that the fault state and map were retired. */
    const bool success=run_smoke(false) && run_smoke(true) && run_smoke(false);
    vTaskSuspendAll(); busy=false; (void)xTaskResumeAll();
    return success;
}
#endif
