#define _GNU_SOURCE
#include "weave_svc_router.h"
#include <assert.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/mman.h>

extern uint32_t weave_port_svc_route_native(uint32_t, uint32_t, uint32_t, uint32_t);
static uint32_t ipsr, control, primask;
static unsigned dispatches;
static bool accepted;
static jmp_buf fatal;
uint32_t __get_IPSR(void) {return ipsr;}
uint32_t __get_CONTROL(void) {return control;}
uint32_t __get_PRIMASK(void) {return primask;}
_Noreturn void mock_crash(const char* msg) {(void)msg;longjmp(fatal,1);}
static bool dispatch(uint32_t exc_return,uint32_t ctrl,uint32_t psp) {
    assert(ipsr == 11 && primask && (ctrl & 1U) && psp == 0x20002000U);
    assert(exc_return == 0xfffffffdU || exc_return == 0xffffffedU);
    ++dispatches; return accepted;
}
static void reject(uint32_t ctrl, uint32_t lr, uint32_t msp) {
    if(!setjmp(fatal)) {
        (void)weave_port_svc_route_native(ctrl, lr, 0x20002000U,msp);
        assert(!"unexpected exception return");
    }
}
int main(void) {
    const uint32_t msp = 0x2002ffe0U, pc = 0x08001002U;
    void* ram = mmap((void*)0x2002f000U,4096,PROT_READ|PROT_WRITE,
                     MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    void* flash = mmap((void*)0x08001000U,4096,PROT_READ|PROT_WRITE,
                       MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    assert(ram != MAP_FAILED && flash != MAP_FAILED);
    uint32_t* frame = (uint32_t*)(uintptr_t)msp;
    uint16_t* instruction = (uint16_t*)flash;
    frame[6] = pc;frame[7] = 1U<<24;*instruction = 0xdf00U;
    ipsr=11;primask=1;
    reject(0,0xfffffff9U,msp); /* cold */
    ipsr=0;weave_port_svc_switch();
    ipsr=11;
    reject(0,0xfffffff9U,msp+4U); /* alignment */
    reject(1,0xfffffff9U,msp); /* not privileged */
    reject(0,0xfffffffdU,msp); /* PSP is not the bootstrap */
    frame[7] |= 1U<<9;reject(0,0xfffffff9U,msp);frame[7] &= ~(1U<<9);
    frame[6] = 0x40000002U;reject(0,0xfffffff9U,msp);frame[6] = pc;
    *instruction = 0xdf7fU;reject(0,0xfffffff9U,msp);*instruction = 0xdf00U;
    primask=0;reject(0,0xfffffff9U,msp);primask=1;
    assert(weave_port_svc_route_native(0,0xfffffff9U,0,msp)==1U);
    reject(0,0xfffffff9U,msp); /* one-shot */
    ipsr=0;weave_port_svc_switch();assert(!weave_port_svc_set_dispatch(dispatch));
    ipsr=11;reject(0,0xfffffff9U,msp);reject(1,0xfffffffdU,msp);assert(!dispatches);
    ipsr=14;primask=0;assert(!weave_port_svc_set_dispatch(dispatch));
    primask=1;assert(!weave_port_svc_set_dispatch(NULL));
    assert(weave_port_svc_set_dispatch(dispatch));assert(!weave_port_svc_set_dispatch(dispatch));
    ipsr=11;accepted=true;
    assert(!weave_port_svc_route_native(1,0xfffffffdU,0x20002000U,msp));
    assert(!weave_port_svc_route_native(5,0xffffffedU,0x20002000U,msp));
    reject(0,0xfffffffdU,msp);reject(1,0xfffffff9U,msp);assert(dispatches==2);
    accepted=false;reject(1,0xfffffffdU,msp);assert(dispatches==3);
    ipsr=14;weave_port_svc_switch();ipsr=11;accepted=true;
    reject(1,0xfffffffdU,msp);assert(dispatches==3); /* no stale callback */
    munmap(ram,4096);munmap(flash,4096);
    puts("SVC router: one-shot bootstrap, frame provenance, masked binding and switch revocation PASS");
}
