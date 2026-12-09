#!/usr/bin/env python3
"""Host-test the actual restricted payload parser and owner lifecycle with kernel doubles."""
from pathlib import Path
import runpy
import shutil
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
LIB = ROOT / 'lib/flipper_application'
pack = runpy.run_path(str(HERE.parent / 'pack_isolated_fap.py'))['make_payload']
assert pack(b'\xfe\xe7', b'abc', 32, 0) == struct.pack('<5I', 0x31495657, 2, 3, 32, 0) + b'\xfe\xe7abc'
assert pack(b'\xfe\xe7', b'abc', 32, 0, 6) == struct.pack('<6I', 0x32495657, 2, 3, 32, 0, 6) + b'\xfe\xe7abc'
for args in [(b'12', b'', 0, 0, 4096), (b'12', b'', 0, 0, -1), (b'', b'', 0, 0), (b'123', b'', 0, 0), (b'12', b'', 0, 1), (b'12', b'', 0, 2), (b'12', b'', -1, 0), (b'12', b'x'*4097, 0, 0), (b'12', b'', 4097, 0)]:
    try:
        pack(*args)
    except ValueError:
        continue
    raise AssertionError('Invalid payload accepted')

with tempfile.TemporaryDirectory(prefix='weave-restricted-fap-') as tmp:
    p = Path(tmp)
    lib = p / 'lib/flipper_application'
    svc = p / 'applications/services/weave'
    for d in [lib / 'elf', svc, p / 'core']:
        d.mkdir(parents=True, exist_ok=True)
    for name in ['weave_fap_restricted.h', 'weave_fap_restricted.c']:
        shutil.copyfile(LIB / name, lib / name)
    for name in ['weave_hardware_policy.h', 'weave_mpu_arena.h', 'weave_mpu_context.h', 'weave_deferred.h', 'weave_deferred.c', 'weave_crypto_cancel.h', 'weave.h']:
        shutil.copyfile(ROOT / 'applications/services/weave' / name, svc / name)
    shutil.copyfile(ROOT / 'lib/FreeRTOS-glue/weave_mpu_switch.h', p / 'weave_mpu_switch.h')
    (lib / 'elf/elf_file.h').write_text('''#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {bool verified; const uint8_t* bytes; size_t size;} ELFFile;
bool elf_file_read_verified_slice(ELFFile*,const char*,size_t,void*,size_t,size_t*);
''')
    (p / 'FreeRTOS.h').write_text('''#pragma once
#include <stdint.h>
typedef uint32_t TickType_t,StackType_t;
typedef struct {uint32_t dummy;} StaticTask_t;
typedef void* TaskHandle_t;
typedef void (*TaskFunction_t)(void*);
#define tskIDLE_PRIORITY 0U
#define pdMS_TO_TICKS(n) (n)
''')
    (p / 'task.h').write_text('''#pragma once
#include <FreeRTOS.h>
#define taskSCHEDULER_RUNNING 1
int xTaskGetSchedulerState(void);
unsigned uxTaskPriorityGet(TaskHandle_t);
void vTaskSuspendAll(void);
int xTaskResumeAll(void);
TaskHandle_t xTaskCreateStatic(TaskFunction_t,const char*,unsigned,void*,unsigned,StackType_t*,StaticTask_t*);
void vTaskDelete(TaskHandle_t);
TickType_t xTaskGetTickCount(void);
TaskHandle_t xTaskGetCurrentTaskHandle(void);
void vTaskDelay(TickType_t);
''')
    (p / 'core/check.h').write_text('''#pragma once
#include <assert.h>
#define furi_check(x) assert(x)
#define furi_crash(x) assert(0 && x)
''')
    (p / 'stm32wbxx.h').write_text('''#pragma once
#include <stdint.h>
#define CONTROL_nPRIV_Msk 1U
uint32_t __get_IPSR(void);
uint32_t __get_PRIMASK(void);
uint32_t __get_BASEPRI(void);
uint32_t __get_CONTROL(void);
void __DSB(void);
void __ISB(void);
void __DMB(void);
''')
    (p / 'weave_dma_guard_i.h').write_text('#pragma once\n#include <stdbool.h>\n#include <stdint.h>\nbool weave_dma_guard_acquire(uint32_t,uint32_t);\nbool weave_dma_guard_valid(uint32_t,uint32_t);\nbool weave_dma_guard_release(uint32_t,uint32_t);\n')
    (p / 'test.c').write_text(r'''
#include "weave_fap_restricted.h"
#include "../../applications/services/weave/weave_deferred.h"
#include "../../applications/services/weave/weave_crypto_cancel.h"
#include "weave_mpu_switch.h"
#include <FreeRTOS.h>
#include <task.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
static _Alignas(8192) uint8_t mem[32768];
static unsigned allocations, frees, deletes, registers, unregs, suspended, installs, removes, binds;
static bool fail_copy, fail_alloc, fail_create, fail_register, timeout, wrong_completion, mapped;
static uint32_t tick, control, priority=16, expected_caps=WEAVE_MPU_CAP_SHA256;
static WeaveFapIsoContext* ctx;
static WeavePortMpuTask registered;
static bool created, dma_lease, fail_dma;
bool weave_dma_guard_acquire(uint32_t b,uint32_t n){assert(b==(uintptr_t)mem&&n==sizeof(mem)&&suspended&&!dma_lease);if(fail_dma)return false;dma_lease=true;return true;}
bool weave_dma_guard_valid(uint32_t b,uint32_t n){return dma_lease&&b==(uintptr_t)mem&&n==sizeof(mem);}
bool weave_dma_guard_release(uint32_t b,uint32_t n){assert(weave_dma_guard_valid(b,n)&&!created&&suspended);dma_lease=false;return true;}
static bool faulted, inject_fault;
static bool deferred_case, submitted;
/* 1: cancel, 2: exit, 3: timeout, 4: MPU violation during work. */
static unsigned crypto_case, crypto_phase, native_steps, native_stops;
static bool native_active;
bool weave_deferred_local_prepare(uint32_t caps){(void)caps;assert(!suspended);return true;}
uint32_t weave_deferred_local_execute(uint32_t g,uint32_t op,const uint8_t* in,size_t n,uint8_t* out,size_t* on){
    (void)in;
    if(!crypto_case) return WEAVE_LOCAL_DENIED;
    assert(g==WeaveLocalCrypto&&op==WeaveCryptoPbkdf2&&n==0&&*on>=32&&!native_active&&!suspended);
    native_active=true;
    for(unsigned i=0;i<20;i++) {
        ++native_steps; tick+=crypto_case==3?60000U:1U;
        if(!weave_deferred_crypto_checkpoint()) {
            native_stops++;native_active=false;*on=0;return WEAVE_LOCAL_FAILED;
        }
    }
    native_active=false;memset(out,0x42,32);*on=32;return 0;
}
bool weave_deferred_local_finish(void){assert(!suspended);return true;}
bool weave_deferred_network_prepare(uint32_t caps){(void)caps;assert(!suspended);return true;}
uint32_t weave_deferred_network_start(uint32_t op,const WeaveDeferredNetRequest* r){(void)op;(void)r;assert(!suspended);return 7;}
bool weave_deferred_network_release(void){assert(!suspended);return true;}
bool weave_deferred_network_status(uint32_t* status){assert(!suspended);*status=2;return true;}
uint32_t __get_IPSR(void){return 0;}
uint32_t __get_PRIMASK(void){return 0;}
uint32_t __get_BASEPRI(void){return 0;}
uint32_t __get_CONTROL(void){return control;}
void __DSB(void){} void __ISB(void){} void __DMB(void){}
int xTaskGetSchedulerState(void){return suspended?0:taskSCHEDULER_RUNNING;}
unsigned uxTaskPriorityGet(TaskHandle_t t){assert(!t);return priority;}
void vTaskSuspendAll(void){suspended++;}
int xTaskResumeAll(void){assert(suspended);suspended--;return 0;}
TickType_t xTaskGetTickCount(void){return tick;}
TaskHandle_t xTaskGetCurrentTaskHandle(void){return &tick;}
bool elf_file_read_verified_slice(ELFFile* e,const char* name,size_t offset,void* out,size_t size,size_t* total){
    assert(!strcmp(name,".weaveiso"));
    if(!e->verified || offset>e->size || size>e->size-offset || (fail_copy&&offset))return false;
    memcpy(out,e->bytes+offset,size); if(total)*total=e->size; return true;
}
bool weave_mpu_arena_alloc(WeaveMpuArena* a,const uint32_t bytes[4],size_t reserve){
    assert(reserve>=4096 && bytes[0]<=8192 && bytes[1]<=8192 && bytes[2]<=8192 && bytes[3]<=8192);
    if(fail_alloc)return false;
    assert(allocations==frees); allocations++; memset(mem,0,sizeof(mem));
    const uintptr_t b=(uintptr_t)mem; assert(b<=UINT32_MAX-sizeof(mem));
    a->allocation=mem;a->allocation_size=sizeof(mem);a->range=(WeaveMpuRange){b,sizeof(mem)};
    a->layout=(WeaveMpuLayout){{b,8192},{b+8192,8192},{b+16384,8192},{b+24576,8192}};
    return true;
}
void weave_mpu_arena_free(WeaveMpuArena* a){if(a->allocation){assert(!created&&!mapped&&!dma_lease);frees++;memset(mem,0,sizeof(mem));*a=(WeaveMpuArena){0};}}
bool weave_mpu_native_install(const WeaveMpuLayout* l,WeaveMpuRange r,unsigned first){assert(l&&r.base==(uintptr_t)mem&&first==3&&!mapped);installs++;mapped=true;return true;}
bool weave_mpu_native_remove(unsigned first){assert(first==3&&mapped);removes++;mapped=false;return true;}
bool weave_mpu_svc_bind_current(const WeaveMpuLayout* l,WeaveMpuRange r,unsigned first,uint32_t capabilities){assert(capabilities==expected_caps);assert(l&&r.base==(uintptr_t)mem&&first==3&&mapped);binds++;return true;}
TaskHandle_t xTaskCreateStatic(TaskFunction_t fn,const char* name,unsigned n,void* c,unsigned prio,StackType_t* stack,StaticTask_t* t){
    assert(suspended&& !created && (uintptr_t)fn==((uintptr_t)mem|1U) && !strcmp(name,"IsoFap") && n==2048 && prio==1 && (void*)stack==mem+24576 && t);
    if(fail_create)return NULL;
    ctx=c; created=true; return &created;
}
bool weave_port_mpu_register(const WeavePortMpuTask* d){assert(created&&suspended&&d->task==&created&&d->bounds.code_base==(uintptr_t)mem);
    if(fail_register)return false;assert(d->quarantine_pc==(uintptr_t)mem+2U);
    assert(*(uint16_t*)(uintptr_t)d->quarantine_pc==0xe7feU);faulted=false;registered=*d;registers++;return true;}
bool weave_port_mpu_faulted(void* t){return t==&created&&registered.task&&faulted;}
bool weave_port_mpu_unregister(void* t){assert(t==&created&&suspended&&!mapped&&registered.task);registered=(WeavePortMpuTask){0};unregs++;return true;}
void vTaskDelete(TaskHandle_t t){assert(t==&created&&created&&!registered.task&&suspended&&!native_active);created=false;deletes++;}
void vTaskDelay(TickType_t dt){assert(!suspended);tick+=dt;
    if(!timeout&&registered.task){assert(registered.install(false));
       if(inject_fault){faulted=true;ctx->result=99;ctx->completion=WEAVE_FAP_ISO_DONE;assert(registered.remove());return;}
       if(crypto_case){
           uint32_t offset=0; WeaveLocalReply reply;
           if(!crypto_phase){
               WeaveLocalCommand cmd={.action=WeaveLocalBegin,.operation=WeaveCryptoPbkdf2,.size=0};
               assert(weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalSubmit),(uint8_t*)&cmd,NULL));
               cmd=(WeaveLocalCommand){.action=WeaveLocalCommit};
               assert(weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalSubmit),(uint8_t*)&cmd,NULL));
               crypto_phase=1;
           } else if(native_active){
               if(crypto_case==1){
                   assert(weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalCancel),NULL,NULL));
                   assert(weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalPoll),(uint8_t*)&offset,(uint8_t*)&reply));
                   assert(reply.state==WEAVE_MPU_DEFER_PENDING&&!reply.size);crypto_phase=2;
               } else if(crypto_case==2){ctx->result=17;ctx->completion=WEAVE_FAP_ISO_DONE;crypto_phase=2;}
               else if(crypto_case==4){faulted=true;crypto_phase=2;}
           } else if(crypto_phase==2 && crypto_case==1){
               assert(weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalPoll),(uint8_t*)&offset,(uint8_t*)&reply));
               assert(reply.state==WEAVE_MPU_DEFER_FAILED&&reply.status==WEAVE_LOCAL_CANCELLED&&!reply.size);
               ctx->result=17;ctx->completion=WEAVE_FAP_ISO_DONE;
           }
           assert(registered.remove());return;
       }
       if(deferred_case){
          uint8_t reply[8]; const uint8_t req[4]={1,0,0,0};
          if(!submitted){assert(weave_deferred_svc(WEAVE_MPU_CALL_DEFER_SUBMIT,req,NULL));submitted=true;assert(registered.remove());return;}
          assert(weave_deferred_svc(WEAVE_MPU_CALL_DEFER_POLL,NULL,reply)&&reply[0]==WEAVE_MPU_DEFER_DONE&&reply[4]==2);
       }assert(ctx->completion==WEAVE_FAP_ISO_PENDING&&ctx->ro_size==3&&ctx->data_size==32);
       assert(!memcmp((void*)(uintptr_t)ctx->ro,"abc",3));assert(!strcmp((void*)(uintptr_t)ctx->args,"hello"));
       assert(!memcmp((void*)(uintptr_t)ctx->data,(uint8_t[32]){0},32));
       ctx->result=17;ctx->completion=wrong_completion?0:WEAVE_FAP_ISO_DONE;assert(registered.remove());}
}
int main(void){
    WeaveFapIsoHeader h={WEAVE_FAP_ISO_MAGIC,2,3,32,0};
    assert(weave_fap_iso_validate(&h,25,512));assert(!weave_fap_iso_validate(&h,24,512));assert(!weave_fap_iso_validate(&h,25,513));
    WeaveFapIsoHeader bad=h;bad.entry_offset=2;assert(!weave_fap_iso_validate(&bad,25,512));bad=h;bad.code_size=UINT32_MAX;assert(!weave_fap_iso_validate(&bad,25,512));bad=h;bad.magic=0;assert(!weave_fap_iso_validate(&bad,25,512));
    uint8_t bytes[25];memcpy(bytes,&h,20);memcpy(bytes+20,"\xfe\xe7" "abc",5);
    ELFFile e={false,bytes,25};WeaveFapIso a={0};
    assert(!weave_fap_iso_load(&a,&e,512)&&!allocations);e.verified=true;
    fail_alloc=true;assert(!weave_fap_iso_load(&a,&e,512));fail_alloc=false;
    fail_copy=true;assert(!weave_fap_iso_load(&a,&e,512)&&allocations==frees);fail_copy=false;
    assert(weave_fap_iso_load(&a,&e,512)&&!memcmp(mem,"\xfe\xe7",2));assert(!weave_fap_iso_load(&a,&e,512));
    control=1;assert(weave_fap_iso_run(&a,"hello")==-1&&!created);control=0;
    priority=1;assert(weave_fap_iso_run(&a,"hello")==-1&&!created);priority=16;
    char too_long[257];memset(too_long,'a',256);too_long[256]=0;assert(weave_fap_iso_run(&a,too_long)==-1&&!created);
    fail_dma=true;assert(weave_fap_iso_run(&a,"hello")==-1&&!created&&!dma_lease);fail_dma=false;
    fail_create=true;assert(weave_fap_iso_run(&a,"hello")==-1&&!created);fail_create=false;
    fail_register=true;assert(weave_fap_iso_run(&a,"hello")==-1&&!created);fail_register=false;
    assert(weave_fap_iso_run(&a,"hello")==17&&!created&&registers==1&&unregs==1&&binds==1&&installs==removes);
    wrong_completion=true;assert(weave_fap_iso_run(&a,"hello")==-1);wrong_completion=false;
    timeout=true;assert(weave_fap_iso_run(&a,"hello")==-1&&tick>=5000&&!created);timeout=false;
    inject_fault=true;assert(weave_fap_iso_run(&a,"hello")==-1&&!created);inject_fault=false;
    assert(weave_fap_iso_run(&a,"hello")==17&&!created);
    assert(registers==unregs&&deletes==6&&suspended==0);weave_fap_iso_free(&a);assert(allocations==frees&&!a.arena.allocation);
    h.magic=WEAVE_FAP_ISO_MAGIC_V2;uint8_t v2[29];memcpy(v2,&h,20);memcpy(v2+24,"\xfe\xe7" "abc",5);
    e=(ELFFile){true,v2,29};uint32_t caps=4096;memcpy(v2+20,&caps,4);
    unsigned before=allocations;assert(!weave_fap_iso_load(&a,&e,512)&&allocations==before);
    caps=WEAVE_MPU_CAP_HMAC_SHA256|WEAVE_MPU_CAP_HKDF_SHA256;memcpy(v2+20,&caps,4);
    e.size=28;assert(!weave_fap_iso_load(&a,&e,512)&&allocations==before);e.size=29;
    e.verified=false;assert(!weave_fap_iso_load(&a,&e,512));e.verified=true;
    assert(weave_fap_iso_load(&a,&e,512)&&a.capabilities==caps);
    /* Changing the source after load cannot modify the kernel-owned grants. */
    memset(v2+20,0,4);expected_caps=caps;assert(weave_fap_iso_run(&a,"hello")==17);
    weave_fap_iso_free(&a);assert(!a.capabilities&&allocations==frees);
    expected_caps=0;assert(weave_fap_iso_load(&a,&e,512)&&!a.capabilities);
    assert(weave_fap_iso_run(&a,"hello")==17);weave_fap_iso_free(&a);
    caps=WEAVE_MPU_CAP_NETWORK_STATUS;memcpy(v2+20,&caps,4);expected_caps=caps;
    assert(weave_fap_iso_load(&a,&e,512)&&a.capabilities==caps);
    deferred_case=true;assert(weave_fap_iso_run(&a,"hello")==17&&submitted);deferred_case=false;
    uint8_t reply[8];assert(!weave_deferred_svc(WEAVE_MPU_CALL_DEFER_POLL,NULL,reply));weave_fap_iso_free(&a);
    caps=WEAVE_MPU_CAP_CRYPTO;memcpy(v2+20,&caps,4);expected_caps=caps;
    assert(weave_fap_iso_load(&a,&e,512));
    for(crypto_case=1;crypto_case<=4;crypto_case++){
        crypto_phase=0;native_steps=0;unsigned stopped=native_stops;
        assert(weave_fap_iso_run(&a,"hello")== (crypto_case>=3?-1:17));
        assert(native_steps==1&&native_stops==stopped+1&&!native_active&&!created&&registers==unregs);
        assert(!weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalCancel),NULL,NULL));
        assert(weave_deferred_crypto_checkpoint()); /* detached hooks */
    }
    crypto_case=0;weave_fap_iso_free(&a);
    puts("Restricted FAP: WVI1/WVI2 signed grants, lifecycle, in-flight crypto CANCEL/EXIT/deadline/MPU fault PASS");
}
''')
    exe = p / 'test'
    subprocess.run(['gcc', '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie', '-DWEAVE_RESTRICTED_FAP',
        '-DWEAVE_NATIVE_FAP_AUTH', '-DWEAVE_EXPERIMENTAL_MPU_TASKS', '-I', str(p), '-I', str(lib),
        str(lib / 'weave_fap_restricted.c'), str(svc / 'weave_deferred.c'), str(p / 'test.c'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

# Exercise the actual common loader branch as well: no legacy relocation or
# asset callback is reached, and neither missing payloads nor plugins map.
base = runpy.run_path(str(HERE / 'test_loader_policy.py'))
stubs = base['app_stubs'].replace('int state;} FlipperApplication;',
    'int state; struct {struct {void* allocation;} arena;} isolated;} FlipperApplication;')
stubs += r'''
static bool payload_ok=true;
static bool load_iso(void* iso,ELFFile* e,uint32_t stack){(void)e;(void)stack;*(void**)iso=payload_ok?iso:NULL;return payload_ok;}
#define weave_fap_iso_load load_iso
'''
main = r'''
int main(void){
    ELFFile e={.sections_count=2,.sec={[1]={".fapmeta",{.sh_type=SHT_PROGBITS,.sh_size=sizeof(Manifest)},false}}};
    FlipperApplication a={.elf=&e}; plugin=true;
    assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidFile);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusUnspecifiedError);
    plugin=false; payload_ok=false; a=(FlipperApplication){.elf=&e};
    assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidFile);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusUnspecifiedError);
    payload_ok=true; a=(FlipperApplication){.elf=&e};
    assert(flipper_application_load(&a,"x",false,NULL)==FlipperApplicationPreloadStatusSuccess);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusUnspecifiedError);
    a=(FlipperApplication){.elf=&e};
    assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusSuccess);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusSuccess);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusUnspecifiedError);
    assert(!loads&&!maps&&!adds&&!callbacks);
    puts("Restricted FAP: common loader rejects legacy fallback and plugins PASS");
}
'''
with tempfile.TemporaryDirectory(prefix='weave-iso-gate-') as tmp:
    p = Path(tmp); c = p / 'test.c'; exe = p / 'test'
    c.write_text(base['prelude'] + base['scanner'] + stubs + base['preload'] + base['mapper'] + main)
    subprocess.run(['gcc','-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-function',
        '-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie','-DWEAVE_RESTRICTED_FAP',
        '-I',str(ROOT/'lib/update_util'),str(c),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
