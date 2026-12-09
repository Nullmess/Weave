#include "thread_list_i.h"
#include "thread_i.h"
#include "kernel.h"
#include "memmgr_heap.h"

/* System-state snapshots contain internal kernel handles even with MPU v2.
   Keep raw kernel APIs confined to this privileged diagnostics unit. */
#define MPU_WRAPPERS_INCLUDED_FROM_API_FILE
#include <FreeRTOS.h>
#include <task.h>
#include <timers.h>
#undef MPU_WRAPPERS_INCLUDED_FROM_API_FILE

#include <stdlib.h>
#include <string.h>
#include "check.h"

#include <furi_hal_interrupt.h>

#include <m-array.h>
#include <m-dict.h>

typedef struct {
    FuriThreadListItem item;
    uintptr_t key;
    UBaseType_t task_number;
    bool captured;
    bool seen;
    char* name;
    char* app_id;
} FuriThreadListEntry;

ARRAY_DEF(FuriThreadListItemArray, FuriThreadListEntry*, M_PTR_OPLIST) // NOLINT

#define M_OPL_FuriThreadListItemArray_t() ARRAY_OPLIST(FuriThreadListItemArray, M_PTR_OPLIST)

DICT_DEF2(
    FuriThreadListItemDict,
    uintptr_t,
    M_DEFAULT_OPLIST,
    FuriThreadListEntry*,
    M_PTR_OPLIST) // NOLINT

#define M_OPL_FuriThreadListItemDict_t() \
    DICT_OPLIST(FuriThreadListItemDict, M_DEFAULT_OPLIST, M_PTR_OPLIST)

struct FuriThreadList {
    FuriThreadListItemArray_t items;
    FuriThreadListItemDict_t search;
    uint32_t runtime_previous;
    uint32_t runtime_current;
    uint32_t isr_previous;
    uint32_t isr_current;
};

static void furi_thread_list_entry_free(FuriThreadListEntry* entry) {
    free(entry->name);
    free(entry->app_id);
    free(entry);
}

FuriThreadList* furi_thread_list_alloc(void) {
    FuriThreadList* instance = calloc(1, sizeof(FuriThreadList));

    FuriThreadListItemArray_init(instance->items);
    FuriThreadListItemDict_init(instance->search);

    return instance;
}

void furi_thread_list_free(FuriThreadList* instance) {
    furi_check(instance);

    FuriThreadListItemArray_it_t it;
    FuriThreadListItemArray_it(it, instance->items);
    while(!FuriThreadListItemArray_end_p(it)) {
        FuriThreadListEntry* entry = *FuriThreadListItemArray_cref(it);
        furi_thread_list_entry_free(entry);
        FuriThreadListItemArray_next(it);
    }

    FuriThreadListItemDict_clear(instance->search);
    FuriThreadListItemArray_clear(instance->items);

    free(instance);
}

size_t furi_thread_list_size(FuriThreadList* instance) {
    furi_check(instance);
    return FuriThreadListItemArray_size(instance->items);
}

FuriThreadListItem* furi_thread_list_get_at(FuriThreadList* instance, size_t position) {
    furi_check(instance);
    furi_check(position < furi_thread_list_size(instance));

    return &(*FuriThreadListItemArray_get(instance->items, position))->item;
}

static FuriThreadListEntry* furi_thread_list_get_entry(FuriThreadList* instance, uintptr_t key) {
    FuriThreadListEntry** found = FuriThreadListItemDict_get(instance->search, key);
    if(found) return *found;

    FuriThreadListEntry* entry = calloc(1, sizeof(FuriThreadListEntry));
    furi_check(entry);
    entry->key = key;
    FuriThreadListItemArray_push_back(instance->items, entry);
    FuriThreadListItemDict_set_at(instance->search, key, entry);
    return entry;
}

FuriThreadListItem* furi_thread_list_get_or_insert(FuriThreadList* instance, FuriThread* thread) {
    furi_check(instance);
    FuriThreadListEntry* entry = furi_thread_list_get_entry(instance, (uintptr_t)thread);
    entry->item.thread = thread;
    return &entry->item;
}

static void furi_thread_list_copy_string(char** owned, const char* value) {
    if(!value) value = "";
    if(*owned && strcmp(*owned, value) == 0) return;
    char* copy = strdup(value);
    furi_check(copy);
    free(*owned);
    *owned = copy;
}

static const char* furi_thread_state_name(eTaskState state) {
    switch(state) {
    case eRunning: return "Running";
    case eReady: return "Ready";
    case eBlocked: return "Blocked";
    case eSuspended: return "Suspended";
    case eDeleted: return "Deleted";
    case eInvalid: return "Invalid";
    default: return "?";
    }
}

bool furi_thread_enumerate(FuriThreadList* thread_list) {
    furi_check(thread_list);
    furi_check(!FURI_IS_IRQ_MODE());
#if (portUSING_MPU_WRAPPERS == 1)
    /* Never expose the raw snapshot/TCB addresses to unprivileged callers. */
    if(__get_CONTROL() & CONTROL_nPRIV_Msk) return false;
#endif
    if(xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED) return false;

    bool result = false;
    vTaskSuspendAll();
    do {
        uint32_t tick = furi_get_tick();
        UBaseType_t count = uxTaskGetNumberOfTasks();
        if(!count || count > SIZE_MAX / sizeof(TaskStatus_t)) break;
        TaskStatus_t* tasks = pvPortMalloc(count * sizeof(TaskStatus_t));
        if(!tasks) break;
        configRUN_TIME_COUNTER_TYPE runtime = 0;
        count = uxTaskGetSystemState(tasks, count, &runtime);
        if(!count) {
            vPortFree(tasks);
            break;
        }

        TaskHandle_t idle = xTaskGetIdleTaskHandle();
        TaskHandle_t timer = xTimerGetTimerDaemonTaskHandle();
        for(UBaseType_t i = 0; i < count; ++i) {
            const TaskStatus_t* status = &tasks[i];
            TaskHandle_t raw = status->xHandle;
            FuriThread* thread = pvTaskGetThreadLocalStoragePointer(raw, 0);
            /* Furi objects and kernel-only TCBs are distinct identities. */
            uintptr_t key = thread ? (uintptr_t)thread : (uintptr_t)raw;
            FuriThreadListEntry* entry = furi_thread_list_get_entry(thread_list, key);
            FuriThreadListItem* item = &entry->item;
            if(!entry->captured || entry->task_number != status->xTaskNumber) {
                item->counter_current = 0;
                item->counter_previous = 0;
                item->cpu = 0.0f;
            }
            entry->captured = true;
            entry->seen = true;
            entry->task_number = status->xTaskNumber;
            item->thread = thread;
            FuriThreadId id = thread ? furi_thread_get_id(thread) : NULL;
            const char* app_id = id ? furi_thread_get_appid(id) : "system";
            furi_thread_list_copy_string(&entry->app_id, app_id ? app_id : "system");
            furi_thread_list_copy_string(&entry->name, status->pcTaskName);
            item->app_id = entry->app_id;
            item->name = entry->name;
            item->priority = status->uxCurrentPriority;
            item->stack_address = (uint32_t)(uintptr_t)status->pxStackBase;
            item->stack_size = thread ? furi_thread_get_configured_stack_size(thread) :
                               raw == idle ? configIDLE_TASK_STACK_DEPTH * sizeof(StackType_t) :
                               raw == timer ? configTIMER_TASK_STACK_DEPTH * sizeof(StackType_t) : 0;
            size_t heap = id ? memmgr_heap_get_thread_memory(id) : MEMMGR_HEAP_UNKNOWN;
            item->heap = heap == MEMMGR_HEAP_UNKNOWN ? 0 : heap;
            item->stack_min_free = status->usStackHighWaterMark * sizeof(StackType_t);
            item->state = furi_thread_state_name(status->eCurrentState);
            item->counter_previous = item->counter_current;
            item->counter_current = status->ulRunTimeCounter;
            item->tick = tick;
        }
        vPortFree(tasks);
        furi_thread_list_process(thread_list, runtime, tick);
        result = true;
    } while(false);
    (void)xTaskResumeAll();
    return result;
}

void furi_thread_list_process(FuriThreadList* instance, uint32_t runtime, uint32_t tick) {
    furi_assert(instance);
    UNUSED(tick);

    instance->runtime_previous = instance->runtime_current;
    instance->runtime_current = runtime;

    instance->isr_previous = instance->isr_current;
    instance->isr_current = furi_hal_interrupt_get_time_in_isr_total();

    const uint32_t runtime_counter = instance->runtime_current - instance->runtime_previous;

    FuriThreadListItemArray_it_t it;
    FuriThreadListItemArray_it(it, instance->items);
    while(!FuriThreadListItemArray_end_p(it)) {
        FuriThreadListEntry* entry = *FuriThreadListItemArray_cref(it);
        FuriThreadListItem* item = &entry->item;
        if(!entry->seen) {
            FuriThreadListItemArray_remove(instance->items, it);
            (void)FuriThreadListItemDict_erase(instance->search, entry->key);
            furi_thread_list_entry_free(entry);
        } else {
            entry->seen = false;
            uint32_t item_counter = item->counter_current - item->counter_previous;
            if(runtime_counter && item_counter && item->counter_previous && item->counter_current) {
                item->cpu = (float)item_counter / (float)runtime_counter * 100.0f;
                if(item->cpu > 200.0f) item->cpu = 0.0f;
            } else {
                item->cpu = 0.0f;
            }

            FuriThreadListItemArray_next(it);
        }
    }
}

float furi_thread_list_get_isr_time(FuriThreadList* instance) {
    const uint32_t runtime_counter = instance->runtime_current - instance->runtime_previous;
    const uint32_t isr_counter = instance->isr_current - instance->isr_previous;

    return runtime_counter ? (float)isr_counter / (float)runtime_counter : 0.0f;
}
