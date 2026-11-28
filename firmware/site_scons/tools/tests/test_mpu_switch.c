#define _GNU_SOURCE
#include "weave_mpu_switch.h"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <sys/mman.h>
#include <stm32wbxx.h>
#include <task.h>
extern uint32_t weave_port_mpu_before_save(uint32_t,uint32_t,uint32_t,void*);
extern uint32_t weave_port_mpu_after_select(void*,uint32_t);
static uint32_t ipsr,primask,control;
static int sched_state;
static void* current=(void*)1;
static unsigned installs,removes,revokes,quarantine_installs;
static bool install_ok=true;
static jmp_buf fault;
MockScb mock_scb;
uint32_t __get_IPSR(void){return ipsr;}
uint32_t __get_PRIMASK(void){return primask;}
uint32_t __get_CONTROL(void){return control;}
void __DSB(void){} void __ISB(void){}
int xTaskGetSchedulerState(void){return sched_state;}
void* xTaskGetCurrentTaskHandle(void){return current;}
_Noreturn void mock_crash(const char* s){(void)s;longjmp(fault,1);}
void weave_port_svc_switch(void){++revokes;}
static bool install(bool quarantined){assert(ipsr==14 && primask);++installs;
    if(quarantined) ++quarantine_installs;
    return install_ok;}
static bool remove_map(void){assert(ipsr==14 && primask);++removes;return true;}
#define REJECT(call) do {if(!setjmp(fault)){call;assert(!"expected rejection");}}while(0)
int main(void){
    const uint32_t base=0x20010000U,pc=0x20011000U,psp=base+128U,sp=psp-36U;
    void* mem=mmap((void*)(uintptr_t)base,8192,PROT_READ|PROT_WRITE,
                    MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    assert(mem!=MAP_FAILED);
    uint32_t* f=(uint32_t*)(uintptr_t)psp;
    f[6]=pc;f[7]=1U<<24;((uint32_t*)(uintptr_t)sp)[8]=0xfffffffdU;
    *(uint16_t*)(uintptr_t)(pc+2U)=0xe7feU;
    WeavePortMpuTask t={(void*)2,{base,512U,pc,32U},install,remove_map,pc+2U};
    assert(!weave_port_frame_range(t.bounds,base+32U,0xfffffffdU));
    assert(!weave_port_frame_range(t.bounds,base+64U,0xfffffffdU));
    assert(weave_port_frame_range(t.bounds,base+72U,0xfffffffdU));
    assert(!weave_port_frame_range(t.bounds,base+480U,0xffffffedU));
    assert(!weave_port_frame_range(t.bounds,psp+4U,0xfffffffdU));
    assert(!weave_port_frame_contents(t.bounds,base+480U,pc,(1U<<24)|(1U<<9)));
    assert(!weave_port_frame_contents(t.bounds,psp,pc+32U,1U<<24));
    assert(!weave_port_frame_contents(t.bounds,psp,pc,1U));
    assert(!weave_port_mpu_register(&t));
    sched_state=taskSCHEDULER_SUSPENDED;control=1;assert(!weave_port_mpu_register(&t));
    control=0;
    WeavePortMpuTask overlap=t; overlap.bounds.code_base=base+64U;
    assert(!weave_port_mpu_register(&overlap));
    overlap=t; overlap.bounds.stack_base+=8U;
    assert(!weave_port_mpu_register(&overlap));
    overlap=t; overlap.quarantine_pc=pc+32U; assert(!weave_port_mpu_register(&overlap));
    overlap=t; overlap.quarantine_pc=pc; assert(!weave_port_mpu_register(&overlap));
    assert(weave_port_mpu_register(&t));assert(!weave_port_mpu_register(&t));
    ipsr=14;primask=0;REJECT(weave_port_mpu_before_save(psp,0xfffffffdU,0,current));
    primask=1;weave_port_mpu_before_save(0,0xffffffedU,0,current);
    REJECT(weave_port_mpu_after_select(t.task,UINT32_MAX));
    ((uint32_t*)(uintptr_t)sp)[8]=0xffffffedU;REJECT(weave_port_mpu_after_select(t.task,sp));
    ((uint32_t*)(uintptr_t)sp)[8]=0xfffffffdU;
    assert(weave_port_mpu_after_select(t.task,sp)==1U && installs==1);
    assert((SCB->CPACR&(15U<<20))==(5U<<20));
    REJECT(weave_port_mpu_before_save(psp,0xfffffffdU,0,t.task));
    REJECT(weave_port_mpu_before_save(psp,0xffffffedU,5,t.task));
    REJECT(weave_port_mpu_before_save(psp,0xfffffffdU,1,current));
    weave_port_mpu_before_save(psp,0xfffffffdU,1,t.task);
    assert(weave_port_mpu_after_select(t.task,sp)==1U && installs==2 && removes==1);
    assert(weave_port_mpu_after_select(current,0)==0 && removes==2);
    assert((SCB->CPACR&(15U<<20))==(15U<<20));
    install_ok=false;REJECT(weave_port_mpu_after_select(t.task,sp));
    assert(weave_port_mpu_after_select(current,0)==0);
    ipsr=0;assert(!weave_port_mpu_unregister(current));assert(weave_port_mpu_unregister(t.task));
    /* Each eligible fault rebuilds a fresh frame without reading the bad PSP. */
    for(unsigned i=0;i<4;i++) {
        const uint32_t causes[]={1U,2U|128U,16U,0U};
        assert(weave_port_mpu_register(&t)); install_ok=true;
        ipsr=14; assert(weave_port_mpu_after_select(t.task,sp)==1);
        current=t.task; control=1; ipsr=4; SCB->CFSR=causes[i]; SCB->ICSR=0;
        current=(void*)1;assert(!weave_port_mpu_memmanage(0xfffffffdU,1));current=t.task;
        assert(!weave_port_mpu_memmanage(0xfffffff1U,1));
        assert(!weave_port_mpu_memmanage(0xfffffffdU,0));
        assert(!weave_port_mpu_memmanage(0xffffffedU,5));
        uint32_t old=SCB->CFSR; SCB->CFSR=8U; /* unstack error */
        assert(!weave_port_mpu_memmanage(0xfffffffdU,1)); SCB->CFSR=old;
        uint32_t safe;
        if(i<3) {
            safe=weave_port_mpu_memmanage(0xfffffffdU,1);
            assert(SCB->ICSR==SCB_ICSR_PENDSVSET_Msk);
            assert(!weave_port_mpu_memmanage(0xfffffffdU,1));
        } else {
            assert(!weave_port_mpu_memmanage(0xfffffffdU,1));
            ipsr=14;safe=weave_port_mpu_before_save(0xfffffffcU,0xfffffffdU,1,t.task);
        }
        assert(safe==base+512U-40U);
        const uint32_t* replacement=(const uint32_t*)(uintptr_t)safe;
        for(unsigned j=0;j<6;j++) assert(replacement[j]==0);
        assert(replacement[6]==pc+2U && replacement[7]==1U<<24);
        ipsr=14;assert(weave_port_mpu_before_save(safe,0xfffffffdU,1,t.task)==safe);
        ((uint32_t*)(uintptr_t)(safe-36U))[8]=0xfffffffdU;
        unsigned q=quarantine_installs;
        assert(weave_port_mpu_after_select(t.task,safe-36U)==1U && quarantine_installs==q+1);
        assert(weave_port_mpu_after_select((void*)1,0)==0);
        current=(void*)1;control=0;ipsr=0;
        assert(weave_port_mpu_faulted(t.task)&&!weave_port_mpu_faulted(current));
        assert(weave_port_mpu_unregister(t.task)&&!weave_port_mpu_faulted(t.task));
    }
    assert(!weave_port_mpu_unregister(t.task));
    munmap(mem,8192);
    puts("MPU switch: bounds, privilege selection, remap, revocation, FPU, ownership and fault quarantine PASS");
}
