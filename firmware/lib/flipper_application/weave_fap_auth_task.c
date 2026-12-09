/* Verify in an isolated kernel-owned stack, rather than in the 2 KiB loader
 * service stack. The worker only reads its private copied inputs. */
#ifdef WEAVE_NATIVE_FAP_AUTH
#include "weave_fap_auth.h"
#include <furi.h>
#include <FreeRTOS.h>
#include <task.h>

#define WEAVE_AUTH_STACK_BYTES 6144U
#define WEAVE_AUTH_HEAP_RESERVE 2048U
extern void* pvPortTryMalloc(size_t size, size_t reserve);

typedef struct {
    StaticTask_t tcb;
    _Alignas(8) StackType_t stack[WEAVE_AUTH_STACK_BYTES / sizeof(StackType_t)];
    uint8_t record[WEAVE_FAP_AUTH_SIZE], key[32], expected[32], digest[32];
    bool has_expected, valid;
    volatile bool complete;
} WeaveFapAuthJob;

static void weave_fap_auth_worker(void* context) {
    WeaveFapAuthJob* job = context;
    const bool valid = weave_fap_auth_verify(job->record, sizeof(job->record), job->key,
        job->has_expected ? job->expected : NULL, job->digest);
    taskENTER_CRITICAL();
    job->valid = valid;
    job->complete = true;
    taskEXIT_CRITICAL();
    /* The caller deletes this task (never self-delete a static TCB). */
    for(;;) vTaskSuspend(NULL);
}

bool weave_fap_auth_verify_task(const uint8_t record[WEAVE_FAP_AUTH_SIZE],
    const uint8_t key[32], const uint8_t* expected, uint8_t digest[32]) {
    if(!record || !key || !digest || FURI_IS_IRQ_MODE() ||
       __get_PRIMASK() || __get_BASEPRI() ||
       xTaskGetSchedulerState() != taskSCHEDULER_RUNNING) return false;
    WeaveFapAuthJob* job = pvPortTryMalloc(sizeof(*job), WEAVE_AUTH_HEAP_RESERVE);
    if(!job) return false;
    job->complete = false;
    job->valid = false;
    job->has_expected = expected != NULL;
    memcpy(job->record, record, sizeof(job->record));
    memcpy(job->key, key, sizeof(job->key));
    if(expected) memcpy(job->expected, expected, sizeof(job->expected));
    TaskHandle_t task = xTaskCreateStatic(weave_fap_auth_worker, "FapAuth",
        sizeof(job->stack) / sizeof(StackType_t), job, uxTaskPriorityGet(NULL),
        job->stack, &job->tcb);
    bool valid = false;
    if(task) {
        const TickType_t start = xTaskGetTickCount();
        while(!job->complete && (TickType_t)(xTaskGetTickCount()-start) < pdMS_TO_TICKS(5000U))
            vTaskDelay(1U);
        /* On a single core the worker cannot execute while the caller deletes
         * its TCB; FreeRTOS immediately reclaims a non-current static task. */
        vTaskDelete(task);
        if(job->complete && job->valid) {
            memcpy(digest, job->digest, sizeof(job->digest));
            valid = true;
        }
    }
    vPortFree(job);
    return valid;
}
#endif
