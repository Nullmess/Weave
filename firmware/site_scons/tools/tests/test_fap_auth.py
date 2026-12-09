#!/usr/bin/env python3
"""Cross-check offline signatures, the actual load gate and worker lifecycle on host."""
from pathlib import Path
import hashlib
import runpy
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
LIB = ROOT/'lib/flipper_application'
MONO = ROOT/'lib/monocypher-4.0.3/src'
# Reuse the loader regression's host doubles and exact extracted state machine.
base = runpy.run_path(str(HERE/'test_loader_policy.py'))
source = (LIB/'flipper_application.c').read_text()
authorize = source[source.index('static bool flipper_application_authorize('):source.index('\n#endif\n\nstatic FlipperApplicationPreloadStatus\n    flipper_application_load(')]
stubs = base['app_stubs'].replace('ELFFile* elf; Manifest manifest;', 'ELFFile* elf; void* storage; Manifest manifest;')
stubs = stubs.replace('static bool elf_file_open(ELFFile* e,const char* p){(void)e;(void)p;return true;}',
                      'static unsigned plain,verified; static uint8_t actual_digest[32];\nstatic bool elf_file_open(ELFFile* e,const char* p){(void)e;(void)p;plain++;return true;}')
stubs = stubs.replace('(void)x;e->verification=e;return elf_file_open(e,p);', '(void)p;verified++;e->verification=e;return !memcmp(x,actual_digest,32);')
extra = r'''
#include "weave_fap_auth.h"
#include <setjmp.h>
#include <stdlib.h>
#include <FreeRTOS.h>
#include <task.h>
static const char weave_fap_root[]=ROOT_HEX;
static uint8_t sidecar[WEAVE_FAP_AUTH_SIZE+1];
static size_t sidecar_size=WEAVE_FAP_AUTH_SIZE;
static bool available=true,short_read,oom,create_fail,no_run;
static unsigned opens,freed,allocs,releases,deleted;
static uint32_t ipsr,primask,basepri,clock_tick;
static int scheduler=taskSCHEDULER_RUNNING;
static File sigfile;
static char sigpath[520];
#define FSAM_READ 0
#define FSOM_OPEN_EXISTING 0
static FuriString* furi_string_alloc_set(const char* s){strcpy(sigpath,s);str.name=sigpath;return &str;}
static void furi_string_cat(FuriString* s,const char* tail){(void)s;strcat(sigpath,tail);}
static const char* furi_string_get_cstr(FuriString* s){return s->name;}
static File* storage_file_alloc(void* s){(void)s;return &sigfile;}
static bool storage_file_open(File* f,const char* p,int a,int m){(void)f;(void)a;(void)m;assert(!strcmp(p,"x.sig"));opens++;return available;}
static size_t storage_file_size(File* f){(void)f;return sidecar_size;}
static size_t storage_file_read(File* f,void* d,size_t n){(void)f;memcpy(d,sidecar,n);return short_read?n-1:n;}
static void storage_file_free(File* f){(void)f;freed++;}
uint32_t __get_IPSR(void){return ipsr;}
uint32_t __get_PRIMASK(void){return primask;}
uint32_t __get_BASEPRI(void){return basepri;}
int xTaskGetSchedulerState(void){return scheduler;}
void* pvPortTryMalloc(size_t n,size_t r){assert(r>=2048);if(oom)return NULL;allocs++;return malloc(n);}
void vPortFree(void* p){releases++;free(p);}
static jmp_buf worker_return;
static StaticTask_t* saved_tcb;
TaskHandle_t xTaskCreateStatic(void(*fn)(void*),const char* name,unsigned n,void* job,unsigned prio,StackType_t* stack,StaticTask_t* tcb){
    assert(fn&&name&&n>=1536&&prio==2&&stack&&tcb&&!( (uintptr_t)stack & 7U));
    if(create_fail)return NULL;
    saved_tcb=tcb;
    if(!no_run && !setjmp(worker_return))fn(job);
    return saved_tcb;
}
void vTaskSuspend(TaskHandle_t t){assert(!t);longjmp(worker_return,1);}
void vTaskDelete(TaskHandle_t t){assert(t);deleted++;}
unsigned uxTaskPriorityGet(TaskHandle_t t){assert(!t);return 2;}
TickType_t xTaskGetTickCount(void){return clock_tick;}
void vTaskDelay(TickType_t t){clock_tick+=t;}
'''
main = r'''
static FlipperApplication new_app(ELFFile* e){e->verification=NULL;return (FlipperApplication){.elf=e};}
int main(int argc,char** argv){
    assert(argc==2);FILE* fp=fopen(argv[1],"rb");assert(fp);assert(fread(sidecar,1,104,fp)==104);assert(fgetc(fp)==EOF);fclose(fp);
    memcpy(actual_digest,sidecar+8,32);
    uint8_t key[32], digest[32], wrong[32]={0};
    assert(weave_fap_auth_parse_key(weave_fap_root,key));
    assert(!weave_fap_auth_parse_key("a",key));assert(!weave_fap_auth_parse_key("0000000000000000000000000000000000000000000000000000000000000000",key));
    assert(!weave_fap_auth_parse_key("ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff",key));
    assert(weave_fap_auth_parse_key(weave_fap_root,key));
    assert(weave_fap_auth_verify_task(sidecar,key,NULL,digest)&&!memcmp(digest,actual_digest,32));
    assert(allocs==1&&releases==1&&deleted==1);
    assert(!weave_fap_auth_verify_task(sidecar,key,wrong,digest));
    for(unsigned i=0;i<104;i++){sidecar[i]^=1;assert(!weave_fap_auth_verify_task(sidecar,key,NULL,digest));sidecar[i]^=1;}
    assert(allocs==releases&&allocs==deleted);
    oom=true;assert(!weave_fap_auth_verify_task(sidecar,key,NULL,digest));oom=false;
    create_fail=true;assert(!weave_fap_auth_verify_task(sidecar,key,NULL,digest));create_fail=false;
    no_run=true;assert(!weave_fap_auth_verify_task(sidecar,key,NULL,digest));no_run=false;
    assert(allocs==releases);
    ipsr=1;assert(!weave_fap_auth_verify_task(sidecar,key,NULL,digest));ipsr=0;
    primask=1;assert(!weave_fap_auth_verify_task(sidecar,key,NULL,digest));primask=0;
    basepri=1;assert(!weave_fap_auth_verify_task(sidecar,key,NULL,digest));basepri=0;
    scheduler=0;assert(!weave_fap_auth_verify_task(sidecar,key,NULL,digest));scheduler=taskSCHEDULER_RUNNING;
    ELFFile e={.sections_count=2,.sec={[1]={".fapmeta",{.sh_type=SHT_PROGBITS,.sh_size=sizeof(Manifest)},false}}};
    FlipperApplication a=new_app(&e);
    available=false;assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidFile&&!verified&&!loads);
    a=new_app(&e);assert(flipper_application_load(&a,"x",false,NULL)==FlipperApplicationPreloadStatusSuccess&&plain==1&&!loads);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusUnspecifiedError);
    available=true;sidecar_size=105;a=new_app(&e);assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidFile&&!verified);
    sidecar_size=103;a=new_app(&e);assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidFile&&!verified);
    sidecar_size=104;short_read=true;a=new_app(&e);assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidFile&&!verified);short_read=false;
    sidecar[70]^=1;a=new_app(&e);assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidFile&&!verified);sidecar[70]^=1;
    a=new_app(&e);assert(flipper_application_load(&a,"x",true,wrong)==FlipperApplicationPreloadStatusInvalidFile&&!verified);
    actual_digest[0]^=1;a=new_app(&e);assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidFile&&verified==1&&!loads);actual_digest[0]^=1;
    plugin=false;a=new_app(&e);assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusSuccess&&verified==2&&loads==1);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusSuccess);
    plugin=true;a=new_app(&e);assert(flipper_application_load(&a,"x",true,actual_digest)==FlipperApplicationPreloadStatusSuccess&&verified==3&&loads==2);
    e.sections_count=3;e.sec[2]=(Section){".fapassets",{.sh_type=SHT_PROGBITS,.sh_size=8},false};a=new_app(&e);
    assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidFile&&!callbacks);
    assert(opens==freed&&allocs==releases);
    puts("Signed FAP: OpenSSL/Monocypher interoperability, worker cleanup, fail-closed preload, verified digest and plugin policy PASS");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp); key=p/'key.pem'; fap=p/'test.fap'; fap.write_bytes(b'test native payload')
    subprocess.run(['openssl','genpkey','-algorithm','ED25519','-out',str(key)],check=True)
    signing=runpy.run_path(str(ROOT/'site_scons/tools/sign_fap.py'))
    root=signing['sign_fap'](fap,key); sig=fap.with_name(fap.name+'.sig')
    assert sig.read_bytes()[8:40]==hashlib.sha256(fap.read_bytes()).digest()
    try: signing['sign_fap'](fap,key)
    except FileExistsError: pass
    else: raise AssertionError('existing signature overwritten')
    (p/'furi.h').write_text('''#include <stdint.h>\nuint32_t __get_IPSR(void),__get_PRIMASK(void),__get_BASEPRI(void);\n#define FURI_IS_IRQ_MODE() (__get_IPSR()!=0)\n''')
    (p/'FreeRTOS.h').write_text('''#pragma once\n#include <stdint.h>\n#include <stddef.h>\ntypedef uint32_t StackType_t,TickType_t;\ntypedef struct{int n;} StaticTask_t;\ntypedef void* TaskHandle_t;\n#define taskSCHEDULER_RUNNING 2\n#define taskENTER_CRITICAL() ((void)0)\n#define taskEXIT_CRITICAL() ((void)0)\n#define pdMS_TO_TICKS(x) (x)\nvoid vPortFree(void*);\n''')
    (p/'task.h').write_text('''#pragma once\n#include "FreeRTOS.h"\nint xTaskGetSchedulerState(void);\nTaskHandle_t xTaskCreateStatic(void(*)(void*),const char*,unsigned,void*,unsigned,StackType_t*,StaticTask_t*);\nvoid vTaskSuspend(TaskHandle_t),vTaskDelete(TaskHandle_t),vTaskDelay(TickType_t);\nunsigned uxTaskPriorityGet(TaskHandle_t);\nTickType_t xTaskGetTickCount(void);\n''')
    c=p/'test.c'; exe=p/'test'
    c.write_text(base['prelude']+base['scanner']+stubs+extra+authorize+base['preload']+base['mapper']+main)
    subprocess.run(['gcc','-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-function',
      '-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie','-DWEAVE_NATIVE_FAP_AUTH',f'-DROOT_HEX="{root}"',
      '-I',str(p),'-I',str(LIB),'-I',str(MONO),'-I',str(MONO/'optional'),'-I',str(ROOT/'lib/update_util'),
      str(c),str(LIB/'weave_fap_auth_task.c'),str(MONO/'monocypher.c'),str(MONO/'optional/monocypher-ed25519.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe),str(sig)],check=True)
