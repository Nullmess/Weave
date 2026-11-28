#include "weave_fap_restricted.h"

bool weave_fap_iso_validate(const WeaveFapIsoHeader* h, size_t section_size, uint32_t stack_size) {
    return h && (h->magic==WEAVE_FAP_ISO_MAGIC || h->magic==WEAVE_FAP_ISO_MAGIC_V2) && h->code_size>=2U &&
        h->code_size<=WEAVE_FAP_ISO_MAX_CODE && !(h->code_size & 1U) &&
        !(h->entry_offset & 1U) && h->entry_offset<=h->code_size-2U &&
        h->ro_size<=WEAVE_FAP_ISO_MAX_RO && h->data_size<=WEAVE_FAP_ISO_MAX_DATA &&
        stack_size>=512U && stack_size<=8192U && !(stack_size & 7U) &&
        section_size==(uint64_t)sizeof(*h)+h->code_size+h->ro_size+
            (h->magic==WEAVE_FAP_ISO_MAGIC_V2?sizeof(uint32_t):0U);
}

#ifdef WEAVE_RESTRICTED_FAP
#if !defined(WEAVE_EXPERIMENTAL_MPU_TASKS) || !defined(WEAVE_NATIVE_FAP_AUTH)
#error "Restricted FAP mode requires the experimental MPU port and native FAP authentication"
#endif
#include "../../applications/services/weave/weave_mpu_context.h"
#include "../../applications/services/weave/weave_deferred.h"
#include <weave_mpu_switch.h>
#include <weave_dma_guard_i.h>
#include <FreeRTOS.h>
#include <task.h>
#include <core/check.h>
#include <stm32wbxx.h>
#include <string.h>
#include <stdatomic.h>

#define ISO_FIRST_MPU_SLOT 3U
#define ISO_HEAP_RESERVE 4096U
#define ISO_SECTION ".weaveiso"
static WeaveFapIso* active;
static StaticTask_t tcb;
static TaskHandle_t active_task;
static _Atomic(TaskHandle_t) crypto_owner;
static WeaveFapIsoContext* crypto_context;
static TickType_t crypto_start, crypto_timeout, crypto_last_yield;
static bool crypto_deadline_expired;
static bool crypto_is_owner(void) {
    return !__get_IPSR() && !__get_PRIMASK() && !__get_BASEPRI() &&
        xTaskGetCurrentTaskHandle()==atomic_load_explicit(&crypto_owner,memory_order_acquire);
}
static bool crypto_continue(void) {
    TickType_t now=xTaskGetTickCount();
    if((TickType_t)(now-crypto_start)>=crypto_timeout) crypto_deadline_expired=true;
    if(crypto_deadline_expired || weave_port_mpu_faulted(active_task) || !crypto_context || crypto_context->completion!=WEAVE_FAP_ISO_PENDING) return false;
    /* Yield at most once per tick, rather than once per MPI or RNG operation. */
    if(now!=crypto_last_yield) {
        vTaskDelay(1U);
        crypto_last_yield=xTaskGetTickCount();
    }
    if((TickType_t)(xTaskGetTickCount()-crypto_start)>=crypto_timeout) crypto_deadline_expired=true;
    return !crypto_deadline_expired && !weave_port_mpu_faulted(active_task) && crypto_context->completion==WEAVE_FAP_ISO_PENDING;
}
static const WeaveDeferredCryptoHooks crypto_hooks={crypto_is_owner,crypto_continue};

bool weave_fap_iso_load(WeaveFapIso* app, ELFFile* elf, uint32_t stack_size) {
    if(!app || app->arena.allocation || !elf) return false;
    size_t section_size=0;
    WeaveFapIsoHeader h;
    if(!elf_file_read_verified_slice(elf,ISO_SECTION,0,&h,sizeof(h),&section_size) ||
       !weave_fap_iso_validate(&h,section_size,stack_size)) return false;
    uint32_t capabilities=WEAVE_MPU_CAP_SHA256;
    size_t offset=sizeof(h);
    if(h.magic==WEAVE_FAP_ISO_MAGIC_V2) {
        if(!elf_file_read_verified_slice(elf,ISO_SECTION,offset,&capabilities,sizeof(capabilities),NULL) ||
           (capabilities & ~WEAVE_MPU_CAP_ALL)) return false;
        offset+=sizeof(capabilities);
    }
    const uint32_t sizes[4]={h.code_size+2U,h.ro_size,
        sizeof(WeaveFapIsoContext)+WEAVE_FAP_ISO_MAX_ARGS+h.data_size,stack_size};
    if(!weave_mpu_arena_alloc(&app->arena,sizes,ISO_HEAP_RESERVE)) return false;
    if(!elf_file_read_verified_slice(elf,ISO_SECTION,offset,
            (void*)(uintptr_t)app->arena.layout.code.base,h.code_size,NULL) ||
       (h.ro_size && !elf_file_read_verified_slice(elf,ISO_SECTION,offset+h.code_size,
            (void*)(uintptr_t)app->arena.layout.readonly.base,h.ro_size,NULL))) {
        weave_fap_iso_free(app);
        return false;
    }
    /* The signed payload is not changed: append a firmware-owned B . stub
     * inside the RX allocation, never in writable application data. */
    *(uint16_t*)(uintptr_t)(app->arena.layout.code.base+h.code_size)=UINT16_C(0xe7fe);
    app->header=h;
    app->capabilities=capabilities;
    return true;
}

static bool install(bool quarantined) {
    if(!active || !weave_dma_guard_valid(active->arena.range.base,active->arena.range.size) || !weave_mpu_native_install(&active->arena.layout,active->arena.range,ISO_FIRST_MPU_SLOT))
        return false;
    if(quarantined) return true; /* No SVC callback after an application fault. */
    if(weave_mpu_svc_bind_current(&active->arena.layout,active->arena.range,ISO_FIRST_MPU_SLOT,active->capabilities))
        return true;
    (void)weave_mpu_native_remove(ISO_FIRST_MPU_SLOT);
    return false;
}
static bool remove_mapping(void) { return weave_mpu_native_remove(ISO_FIRST_MPU_SLOT); }

int32_t weave_fap_iso_run(WeaveFapIso* app, const char* args) {
    if(!app || !app->arena.allocation || __get_IPSR() || __get_PRIMASK() || __get_BASEPRI() ||
       (__get_CONTROL() & CONTROL_nPRIV_Msk) || xTaskGetSchedulerState()!=taskSCHEDULER_RUNNING ||
       uxTaskPriorityGet(NULL)<=tskIDLE_PRIORITY+1U) return -1;
    size_t n=0;
    if(args) {
        while(n<WEAVE_FAP_ISO_MAX_ARGS && args[n]) ++n;
        if(n==WEAVE_FAP_ISO_MAX_ARGS) return -1;
    }
    if((app->capabilities & WEAVE_MPU_CAP_NETWORK_IO) &&
       !weave_deferred_network_prepare(app->capabilities)) return -1;
    if((app->capabilities & WEAVE_MPU_CAP_LOCAL) && !weave_deferred_local_prepare(app->capabilities)) return -1;
    vTaskSuspendAll();
    if(active || !weave_dma_guard_acquire(app->arena.range.base,app->arena.range.size)) { (void)xTaskResumeAll(); return -1; }
    if(!weave_deferred_begin()) {
        if(!weave_dma_guard_release(app->arena.range.base,app->arena.range.size)) furi_crash("DMA lease");
        (void)xTaskResumeAll(); return -1;
    }
    active=app;
    WeaveMpuLayout* l=&app->arena.layout;
    WeaveFapIsoContext* c=(WeaveFapIsoContext*)(uintptr_t)l->data.base;
    memset(c,0,l->data.size);
    c->completion=WEAVE_FAP_ISO_PENDING;
    c->ro=l->readonly.base; c->ro_size=app->header.ro_size;
    c->args=l->data.base+sizeof(*c);
    c->data=c->args+WEAVE_FAP_ISO_MAX_ARGS; c->data_size=app->header.data_size;
    if(n) memcpy((void*)(uintptr_t)c->args,args,n);
    /* Only the copied arena addresses reach the application. No kernel object,
     * caller pointer, firmware import or privileged ELF callback is exposed. */
    __DSB(); __ISB();
    TaskHandle_t task=xTaskCreateStatic((TaskFunction_t)(uintptr_t)
        ((l->code.base+app->header.entry_offset)|1U),"IsoFap",l->stack.size/sizeof(StackType_t),
        c,tskIDLE_PRIORITY+1U,(StackType_t*)(uintptr_t)l->stack.base,&tcb);
    if(!task) { weave_deferred_end(); active=NULL; if(!weave_dma_guard_release(app->arena.range.base,app->arena.range.size)) furi_crash("DMA lease"); (void)xTaskResumeAll(); return -1; }
    const WeavePortMpuTask descriptor={task,
        {l->stack.base,l->stack.size,l->code.base,l->code.size},install,remove_mapping,
        l->code.base+app->header.code_size};
    if(!weave_port_mpu_register(&descriptor)) {
        vTaskDelete(task); weave_deferred_end(); active=NULL; if(!weave_dma_guard_release(app->arena.range.base,app->arena.range.size)) furi_crash("DMA lease"); (void)xTaskResumeAll(); return -1;
    }
    active_task=task;
    (void)xTaskResumeAll();
    const TickType_t start=xTaskGetTickCount();
    const uint32_t timeout_ms=(app->capabilities & (WEAVE_MPU_CAP_NETWORK_IO|WEAVE_MPU_CAP_LOCAL))?60000U:WEAVE_FAP_ISO_TIMEOUT_MS;
    crypto_owner=xTaskGetCurrentTaskHandle(); crypto_context=c;
    crypto_start=start; crypto_timeout=pdMS_TO_TICKS(timeout_ms);
    crypto_last_yield=start-1U; crypto_deadline_expired=false;
    weave_deferred_crypto_hooks(&crypto_hooks);
    while(!weave_port_mpu_faulted(task) && c->completion==WEAVE_FAP_ISO_PENDING &&
          (TickType_t)(xTaskGetTickCount()-start)<pdMS_TO_TICKS(timeout_ms)) {
        weave_deferred_service(weave_deferred_network_status);
        if(app->capabilities & WEAVE_MPU_CAP_NETWORK_IO)
            weave_deferred_network_service(weave_deferred_network_start,weave_deferred_network_release);
        if(!weave_port_mpu_faulted(task) && c->completion==WEAVE_FAP_ISO_PENDING && (app->capabilities & WEAVE_MPU_CAP_LOCAL))
            weave_deferred_local_service(weave_deferred_local_execute);
        if(!weave_port_mpu_faulted(task) && c->completion==WEAVE_FAP_ISO_PENDING) vTaskDelay(1U);
    }
    if((TickType_t)(xTaskGetTickCount()-start)>=pdMS_TO_TICKS(timeout_ms)) crypto_deadline_expired=true;
    weave_deferred_crypto_hooks(NULL);
    crypto_context=NULL; crypto_owner=NULL;
    vTaskSuspendAll();
    const bool memory_fault=weave_port_mpu_faulted(task);
    active_task=NULL;
    if(!weave_port_mpu_unregister(task)) furi_crash("Restricted FAP teardown");
    vTaskDelete(task);
    (void)xTaskResumeAll(); /* native context release can block */
    const bool drained=!(app->capabilities & WEAVE_MPU_CAP_NETWORK_IO) ||
        weave_deferred_network_finish(weave_deferred_network_release);
    const bool local_drained=!(app->capabilities & WEAVE_MPU_CAP_LOCAL) || weave_deferred_local_finish();
    weave_deferred_end();
    __DMB();
    const int32_t result=!memory_fault && drained && local_drained && !crypto_deadline_expired && c->completion==WEAVE_FAP_ISO_DONE?c->result:-1;
    vTaskSuspendAll();
    if(!weave_dma_guard_release(app->arena.range.base,app->arena.range.size)) furi_crash("DMA lease");
    active=NULL; (void)xTaskResumeAll();
    return result;
}
void weave_fap_iso_free(WeaveFapIso* app) {
    if(!app) return;
    furi_check(active!=app);
    weave_mpu_arena_free(&app->arena);
    app->header=(WeaveFapIsoHeader){0};
    app->capabilities=0;
}
#endif
