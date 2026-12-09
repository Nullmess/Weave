#!/usr/bin/env python3
"""Test Furi's actual handle lifecycle with a scheduler/opaque-handle double.
This does not test the MPU port or real interrupt scheduling.
"""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[3]
source = (ROOT / 'furi/core/thread.c').read_text()


def function(name):
    import re
    match = re.search(r'^.*\b' + name + r'\([^;\n]*\) \{', source, re.M)
    assert match, name
    start = match.start()
    end = source.index('\n}', match.end()) + 2
    return source[start:end]


PRELUDE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#define furi_check(x) assert(x)
typedef void* TaskHandle_t;
typedef void* FuriThreadId;
typedef unsigned FuriThreadPriority;
typedef unsigned StackType_t;
typedef unsigned StaticTask_t;
typedef int BaseType_t;
typedef unsigned UBaseType_t;
enum { FuriThreadStateStopped, FuriThreadStateStarting, FuriThreadStateRunning,
       FuriThreadStateStopping, taskSCHEDULER_NOT_STARTED=0, pdFALSE=0, pdPASS=1, pdFAIL=0,
       FuriStatusErrorParameter=-4, FuriStatusError=-1, eSetBits=1, eNoAction=0 };
#define THREAD_NOTIFY_INDEX 1
#define THREAD_FLAGS_INVALID_BITS (~((1UL<<31)-1U))
typedef struct { StaticTask_t container; TaskHandle_t volatile task_handle; StackType_t* stack_buffer;
    int state; void (*callback)(void*); const char* name; size_t stack_size; unsigned priority;
} FuriThread;
static bool irq, scheduler, deleted, reject_notify;
static unsigned critical_depth, yields;
static unsigned suspensions, notifications, event_notifications, generation;
static FuriThread* child;
static void* tls;
static TaskHandle_t handle;
static uint32_t flag_word;
#define FURI_IS_IRQ_MODE() irq
static void furi_thread_body(void* p) {(void)p;}
static void furi_thread_set_state(FuriThread* t, int state) {
    if(state==FuriThreadStateStopped) assert(!t->task_handle && deleted && !tls);
    t->state=state;
}
static int xTaskGetSchedulerState(void) {return scheduler;}
static void vTaskSuspendAll(void) {++suspensions;}
static int xTaskResumeAll(void) {
    assert(suspensions);
    if(!--suspensions) assert(child->task_handle==handle && tls==child);
    return 0;
}
static TaskHandle_t xTaskCreateStatic(void (*fn)(void*),const char* name,uint32_t depth,
    void* context,unsigned priority,StackType_t* stack,StaticTask_t* container) {
    (void)fn;(void)name;(void)priority; assert(depth && stack && container);
    assert(!scheduler || suspensions);
    child=context;assert(!child->task_handle);
    handle=(void*)(uintptr_t)(++generation+100U); deleted=false; tls=NULL;
    return handle;
}
static void* pvTaskGetThreadLocalStoragePointer(TaskHandle_t h,int i) {
    assert(h==handle && !deleted && i==0);return tls;
}
static void vTaskSetThreadLocalStoragePointer(TaskHandle_t h,int i,void* p) {
    assert(h==handle && !deleted && i==0);
    if(p) assert(p==child && child->task_handle==handle && !tls && (!scheduler || suspensions));
    else assert(!child->task_handle && tls==child);
    tls=p;
}
static void vTaskDelete(TaskHandle_t h) {assert(h==handle && !tls && !child->task_handle);deleted=true;}
static unsigned uxTaskPriorityGet(TaskHandle_t h) {assert(h==handle && !deleted);return 23;}
static void taskENTER_CRITICAL(void) {assert(!irq);++critical_depth;}
static void taskEXIT_CRITICAL(void) {assert(!irq && critical_depth);--critical_depth;}
static UBaseType_t taskENTER_CRITICAL_FROM_ISR(void) {assert(irq);return critical_depth++;}
static void taskEXIT_CRITICAL_FROM_ISR(UBaseType_t mask) {assert(irq && critical_depth==mask+1);critical_depth=mask;}
static int xTaskNotifyAndQueryIndexed(TaskHandle_t h,int index,uint32_t flags,int action,uint32_t* out) {
    assert(h==handle && !deleted && index==1 && action==eSetBits && critical_depth);
    if(reject_notify) return pdFAIL;
    *out=flag_word;flag_word|=flags;++notifications;return pdPASS;
}
static int xTaskNotifyAndQueryIndexedFromISR(TaskHandle_t h,int i,uint32_t f,int a,uint32_t* out,BaseType_t* y) {
    assert(irq && y && critical_depth);int result=xTaskNotifyAndQueryIndexed(h,i,f,a,out);
    if(result==pdPASS) *y=1;
    return result;
}
#define portYIELD_FROM_ISR(x) do {assert(!critical_depth);if(x) ++yields;} while(0)
static void furi_event_loop_thread_flag_callback(FuriThreadId id) {
    assert(id==handle && !deleted && critical_depth);++event_notifications;
}
'''
MAIN = r'''
int main(void) {
    StackType_t stack[64];
    FuriThread t={.stack_buffer=stack,.stack_size=sizeof(stack),.callback=furi_thread_body,.priority=16};
    assert(furi_thread_get_id(&t)==NULL && furi_thread_get_priority(&t)==16);
    assert(furi_thread_flags_set(NULL,1)==(uint32_t)FuriStatusErrorParameter);
    for(unsigned n=0;n<3;++n) {
        scheduler=n!=0;
        if(n==2) suspensions=1;
        furi_thread_start(&t);
        assert(suspensions==(n==2?1U:0U));
        suspensions=0;
        assert(t.state==FuriThreadStateStarting && furi_thread_get_id(&t)==handle && tls==&t);
        assert(furi_thread_get_id(&t)!=(void*)&t && furi_thread_get_priority(&t)==23);
        assert(furi_thread_flags_set(handle,0x80000000U)==(uint32_t)FuriStatusErrorParameter);
        assert(furi_thread_flags_set(handle,1)==1);
        irq=true;assert(furi_thread_flags_set(handle,2)==3);irq=false;
        reject_notify=true;
        assert(furi_thread_flags_set(handle,4)==(uint32_t)FuriStatusError);
        irq=true;assert(furi_thread_flags_set(handle,4)==(uint32_t)FuriStatusError);irq=false;
        reject_notify=false;assert(flag_word==3 && !critical_depth);
        t.state=FuriThreadStateStopping;
        furi_thread_scrub_task(&t);
        assert(t.state==FuriThreadStateStopped && furi_thread_get_id(&t)==NULL);
        assert(furi_thread_get_priority(&t)==16);
        assert(furi_thread_flags_set(furi_thread_get_id(&t),1)==(uint32_t)FuriStatusErrorParameter);
        flag_word=0;
    }
    assert(notifications==6 && event_notifications==6 && yields==3);
    puts("Furi handle lifecycle: pre-scheduler, running, nested suspension, opaque handles, restart and IRQ notification PASS");
}
'''

if __name__ == '__main__':
    names = ('furi_thread_start', 'furi_thread_get_id', 'furi_thread_get_priority',
             'furi_thread_scrub_task', 'furi_thread_flags_set')
    with tempfile.TemporaryDirectory(prefix='weave-thread-handles-') as tmp:
        c = Path(tmp)/'test.c'
        exe = Path(tmp)/'test'
        c.write_text(PRELUDE+'\n'.join(function(n) for n in names)+MAIN)
        subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-O1','-g',
                        '-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie',
                        str(c),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
