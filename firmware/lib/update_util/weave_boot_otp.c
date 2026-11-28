#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
#include "weave_boot_policy.h"
#include "../../applications/services/weave/weave_otp_anchor.h"
#include <stm32wbxx.h>
#include <mbedtls/sha256.h>
#include <string.h>
#include <FreeRTOS.h>
#include <task.h>
#include <stm32wb55_linker.h>
#if WEAVE_BOOT_OTP_AUTHENTICATION != 1 || defined(WEAVE_OTP_PROVISIONING_ENABLED)
#error "Authenticated update must be read-only and explicitly enabled"
#endif
#if !defined(WEAVE_BOOT_OTP_OFFSET) || !defined(WEAVE_BOOT_OTP_SIZE) || !defined(WEAVE_BOOT_OTP_ROOT_KEY) || !defined(WEAVE_BOOT_OTP_SCOPE)
#error "Explicit OTP window, public key and scope required for both firmware and updater"
#endif
_Static_assert(WEAVE_BOOT_OTP_OFFSET >= 128U && !(WEAVE_BOOT_OTP_OFFSET & 7U) &&
    WEAVE_BOOT_OTP_SIZE >= WEAVE_OTP_ANCHOR_RECORD_SIZE &&
    WEAVE_BOOT_OTP_SIZE % WEAVE_OTP_ANCHOR_RECORD_SIZE == 0U &&
    WEAVE_BOOT_OTP_OFFSET <= 1024U && WEAVE_BOOT_OTP_SIZE <= 1024U - WEAVE_BOOT_OTP_OFFSET,
    "Approved OTP window required");
static const uint8_t root[] = WEAVE_BOOT_OTP_ROOT_KEY;
static const uint8_t scope[] = WEAVE_BOOT_OTP_SCOPE;
_Static_assert(sizeof(root) == 32U && sizeof(scope) == 32U, "OTP key/scope size");
static bool boot_digest_authorized(const uint8_t digest[32]) {
    return weave_otp_anchor_verify_digest((const volatile uint8_t*)(uintptr_t)(OTP_AREA_BASE + WEAVE_BOOT_OTP_OFFSET),
        WEAVE_BOOT_OTP_SIZE, scope, root, digest) == WeaveTrustOk;
}
/* The preparation RPC can run on a small stack. Never run Ed25519 there. */
extern void* pvPortTryMalloc(size_t size, size_t reserve);
typedef struct {
    StaticTask_t tcb;
    _Alignas(8) StackType_t stack[8192U / sizeof(StackType_t)];
    uint8_t digest[32];
    bool valid;
    volatile bool complete;
} BootVerifyJob;
static void boot_verify_worker(void* context) {
    BootVerifyJob* job = context;
    const bool valid = boot_digest_authorized(job->digest);
    taskENTER_CRITICAL();
    job->valid = valid;
    job->complete = true;
    taskEXIT_CRITICAL();
    for(;;) vTaskSuspend(NULL);
}
bool weave_boot_table_authorized(const WeaveBootTable* t) {
    uint8_t digest[32];
    if(__get_IPSR() || (__get_CONTROL() & CONTROL_nPRIV_Msk) ||
       !weave_boot_table_valid(t) || mbedtls_sha256(t->bytes, t->size, digest, 0) != 0) return false;
    const BaseType_t state = xTaskGetSchedulerState();
    if(state == taskSCHEDULER_NOT_STARTED) {
        /* Only the boot thread on the explicitly enlarged MSP. */
        return !(__get_CONTROL() & CONTROL_SPSEL_Msk) &&
            (uintptr_t)&_stack_size >= 8192U && boot_digest_authorized(digest);
    }
    if(state != taskSCHEDULER_RUNNING || __get_PRIMASK() || __get_BASEPRI()) return false;
    BootVerifyJob* job = pvPortTryMalloc(sizeof(*job), 2048U);
    if(!job) return false;
    memcpy(job->digest, digest, sizeof(digest));
    job->complete = false;
    job->valid = false;
    TaskHandle_t worker = xTaskCreateStatic(boot_verify_worker, "BootVerify",
        sizeof(job->stack) / sizeof(StackType_t), job, uxTaskPriorityGet(NULL), job->stack, &job->tcb);
    bool valid = false;
    if(worker) {
        const TickType_t start = xTaskGetTickCount();
        while(!job->complete && (TickType_t)(xTaskGetTickCount() - start) < pdMS_TO_TICKS(10000U)) vTaskDelay(1U);
        vTaskDelete(worker);
        valid = job->complete && job->valid;
    }
    vPortFree(job);
    return valid;
}
#endif
