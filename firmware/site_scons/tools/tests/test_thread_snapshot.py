#!/usr/bin/env python3
"""Exercise the real Furi thread list with synthetic kernel snapshots and M*LIB."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[3]
SOURCE = (ROOT / 'furi/core/thread_list.c').read_text()
HEADER = (ROOT / 'furi/core/thread_list.h').read_text()
PUBLIC_ITEM = HEADER[HEADER.index('typedef struct {'):HEADER.index('} FuriThreadListItem;') + len('} FuriThreadListItem;')]
# Only platform includes are replaced; container logic and list operations use real M*LIB.
SOURCE = re.sub(r'^#include (?!<m-(?:array|dict)\.h>).*\n', '', SOURCE, flags=re.M)
PRELUDE = r'''
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define furi_check(x) assert(x)
#define furi_assert(x) assert(x)
#define UNUSED(x) ((void)(x))
#define portUSING_MPU_WRAPPERS 1
#define CONTROL_nPRIV_Msk 1U
#define configIDLE_TASK_STACK_DEPTH 128U
#define configTIMER_TASK_STACK_DEPTH 256U
#define configRUN_TIME_COUNTER_TYPE uint32_t
#define MEMMGR_HEAP_UNKNOWN UINT32_MAX
#define taskSCHEDULER_NOT_STARTED 0
#define taskSCHEDULER_RUNNING 1
typedef void* TaskHandle_t;
typedef void* FuriThreadId;
typedef uint32_t StackType_t;
typedef size_t UBaseType_t;
typedef unsigned FuriThreadPriority;
typedef struct { FuriThreadId id; const char* appid; size_t size; } FuriThread;
typedef struct FuriThreadList FuriThreadList;
typedef enum {eRunning,eReady,eBlocked,eSuspended,eDeleted,eInvalid} eTaskState;
typedef struct {
    TaskHandle_t xHandle; const char* pcTaskName; UBaseType_t xTaskNumber;
    eTaskState eCurrentState; UBaseType_t uxCurrentPriority;
    uint32_t ulRunTimeCounter; StackType_t* pxStackBase; uint32_t usStackHighWaterMark;
} TaskStatus_t;
static bool unprivileged, scheduler=true, snapshot_failure;
static unsigned suspended, calls;
static uint32_t runtime=1000, tick=7, isr_time=100;
static TaskStatus_t snapshots[4];
static size_t snapshot_count=3;
static int raw_furi, raw_idle, raw_timer, raw_other;
static FuriThread app = {(void*)(uintptr_t)21, NULL, 1536};
static uint32_t __get_CONTROL(void) {return unprivileged?1:0;}
#define FURI_IS_IRQ_MODE() false
static int xTaskGetSchedulerState(void) {return scheduler;}
static void vTaskSuspendAll(void) {++suspended;}
static int xTaskResumeAll(void) {assert(suspended);--suspended;return 0;}
static uint32_t furi_get_tick(void) {return tick;}
static UBaseType_t uxTaskGetNumberOfTasks(void) {assert(suspended);return snapshot_count;}
static void* pvPortMalloc(size_t n) {return malloc(n);}
static void vPortFree(void* p) {free(p);}
static UBaseType_t uxTaskGetSystemState(TaskStatus_t* out,UBaseType_t n,uint32_t* run) {
    assert(suspended && n==snapshot_count);++calls;
    if(snapshot_failure) return 0;
    memcpy(out,snapshots,n*sizeof(*out));*run=runtime;return n;
}
static TaskHandle_t xTaskGetIdleTaskHandle(void) {return &raw_idle;}
static TaskHandle_t xTimerGetTimerDaemonTaskHandle(void) {return &raw_timer;}
static void* pvTaskGetThreadLocalStoragePointer(TaskHandle_t raw,int index) {
    assert(suspended && index==0 && raw!=app.id);
    return raw==&raw_furi?&app:NULL;
}
static FuriThreadId furi_thread_get_id(FuriThread* t) {assert(t==&app);return t->id;}
static const char* furi_thread_get_appid(FuriThreadId id) {assert(id==app.id);return app.appid;}
static size_t furi_thread_get_configured_stack_size(const FuriThread* t) {assert(t==&app);return t->size;}
static size_t memmgr_heap_get_thread_memory(FuriThreadId id) {assert(id==app.id);return 42;}
static uint32_t furi_hal_interrupt_get_time_in_isr_total(void) {return isr_time;}
void furi_thread_list_process(FuriThreadList*,uint32_t,uint32_t);
'''
MAIN = r'''
int main(void) {
    StackType_t stack[32];
    char* name=strdup("App"); char* appid=strdup("test.app");
    app.appid=appid;
    snapshots[0]=(TaskStatus_t){&raw_furi,name,10,eRunning,16,200,stack,8};
    snapshots[1]=(TaskStatus_t){&raw_idle,"Idle",11,eReady,0,100,stack,10};
    snapshots[2]=(TaskStatus_t){&raw_timer,"Timer",12,eBlocked,2,30,stack,12};
    FuriThreadList* list=furi_thread_list_alloc();
    assert(furi_thread_list_get_isr_time(list)==0);
    unprivileged=true;assert(!furi_thread_enumerate(list)&&calls==0);unprivileged=false;
    scheduler=false;assert(!furi_thread_enumerate(list)&&calls==0);scheduler=true;
    FuriThreadListItem* item=furi_thread_list_get_or_insert(list,&app);
    assert(furi_thread_enumerate(list)&&!suspended&&furi_thread_list_size(list)==3);
    assert(furi_thread_list_get_at(list,0)==item && item->thread==&app);
    assert(item->stack_size==1536 && item->stack_min_free==32 && item->heap==42);
    assert(furi_thread_list_get_at(list,1)->thread==NULL && furi_thread_list_get_at(list,1)->stack_size==512);
    assert(furi_thread_list_get_at(list,2)->thread==NULL && furi_thread_list_get_at(list,2)->stack_size==1024);
    free(name);free(appid);
    assert(!strcmp(item->name,"App") && !strcmp(item->app_id,"test.app"));
    snapshots[0].pcTaskName="New App";app.appid="new.app";
    snapshots[0].ulRunTimeCounter=250;runtime=1100;
    assert(furi_thread_enumerate(list)&&item->cpu==50.0f);
    snapshot_failure=true;assert(!furi_thread_enumerate(list)&&!suspended&&furi_thread_list_size(list)==3);snapshot_failure=false;
    // A restarted task may reuse both Furi object and TCB address. Runtime must not carry over.
    snapshots[0].xTaskNumber=13;snapshots[0].ulRunTimeCounter=5;runtime=1200;
    // Drop the timer in the SAME tick; add an unknown kernel task.
    snapshots[2]=(TaskStatus_t){&raw_other,"Other",14,eReady,3,0,stack,0};
    assert(furi_thread_enumerate(list)&&furi_thread_list_size(list)==3);
    assert(item->cpu==0 && !strcmp(item->name,"New App"));
    assert(furi_thread_list_get_at(list,2)->stack_size==0 && !strcmp(furi_thread_list_get_at(list,2)->name,"Other"));
    snapshot_count=1;assert(furi_thread_enumerate(list)&&furi_thread_list_size(list)==1);
    assert(furi_thread_list_get_isr_time(list)==0 && item->cpu==0);
    furi_thread_list_free(list);
    puts("Furi snapshots: opaque IDs, kernel tasks, owned strings, restart, same-tick removal and privilege gate PASS");
}
'''

if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='weave-thread-snapshot-') as tmp:
        source = Path(tmp) / 'test.c'
        exe = Path(tmp) / 'test'
        source.write_text(PRELUDE + PUBLIC_ITEM + '\n' + SOURCE + MAIN)
        subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie',
                        '-I', str(ROOT / 'lib/mlib'), str(source), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
