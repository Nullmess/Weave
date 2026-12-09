#include "weave_mpu_context.h"
#include "weave_security.h"
#include <weave_svc_router.h>
#include <stm32wbxx.h>
#include <assert.h>
#include <stdio.h>

MockRcc rcc;
MockFpu fpu;
DMA_Channel_TypeDef mock_channels[2][7];
static uint32_t ipsr=11,primask=1,psp=0x20001000,control=1;
static unsigned calls;
static bool change_clock, mapping_valid=true;
static WeaveSvcDispatch bound;
bool weave_mpu_native_matches(const WeaveMpuLayout* l, WeaveMpuRange a, unsigned first) {
    return l && a.base==SRAM1_BASE && first==3 && mapping_valid;
}
bool weave_port_svc_set_dispatch(WeaveSvcDispatch callback) {
    if(bound || !callback) return false;
    bound=callback; return true;
}
uint32_t __get_IPSR(void){return ipsr;}
uint32_t __get_PRIMASK(void){return primask;}
uint32_t __get_PSP(void){return psp;}
uint32_t __get_CONTROL(void){return control;}
void __DSB(void){if(change_clock) rcc.AHB1ENR ^= 1U;}
int mbedtls_sha256(const uint8_t* in,size_t n,uint8_t* out,int mode){
    (void)in;(void)n;(void)out;(void)mode;assert(!"hash not expected in gate test");return -1;
}
WeaveMpuSvcResult weave_mpu_svc_complete(const WeaveMpuLayout* l,WeaveMpuRange a,
    const WeaveMpuSvcContext* c,const WeaveMpuCallBackend* b){
    assert(l && a.base==SRAM1_BASE && c->frame_address==psp && b->copy_from && b->copy_to && b->sha256 && b->capabilities==WEAVE_MPU_CAP_SHA256);
    ++calls;return WeaveMpuSvcCompleted;
}
bool weave_security_hmac_sha256(const uint8_t* k,size_t kn,const uint8_t* d,size_t n,uint8_t out[32]) {
    (void)k;(void)kn;(void)d;(void)n;(void)out;return false;
}
bool weave_security_hkdf_sha256(const uint8_t* k,size_t kn,const uint8_t* s,size_t sn,const uint8_t* i,size_t in,uint8_t* o,size_t on) {
    (void)k;(void)kn;(void)s;(void)sn;(void)i;(void)in;(void)o;(void)on;return false;
}
static const WeaveMpuLayout layout={0};
static const WeaveMpuRange arena={SRAM1_BASE,4096};
static const WeaveMpuSvcContext context={WEAVE_MPU_EXC_RETURN_THREAD_PSP,3,0x20001000};
static void reject(void){unsigned before=calls;
    assert(weave_mpu_svc_dispatch_native(&layout,arena,&context,WEAVE_MPU_CAP_SHA256)==WeaveMpuSvcInvalidFrame);
    assert(calls==before);
}
bool weave_dma_guard_valid(uint32_t base,uint32_t size) {
    if(base!=arena.base || size!=arena.size || change_clock) return false;
    for(unsigned d=0;d<2;++d)for(unsigned c=0;c<7;++c)
        if(mock_channels[d][c].CCR & 1U) return false;
    return true;
}
int main(void){
    rcc.AHB1ENR=3;
    assert(weave_mpu_svc_dispatch_native(&layout,arena,&context,WEAVE_MPU_CAP_SHA256)==WeaveMpuSvcCompleted);
    for(unsigned d=0;d<2;++d)for(unsigned c=0;c<7;++c){
        mock_channels[d][c].CCR=1;reject();mock_channels[d][c].CCR=0;
    }
    fpu.FPCCR=1;reject();fpu.FPCCR=0;
    ipsr=10;reject();ipsr=11;
    primask=0;reject();primask=1;
    psp+=8;reject();psp-=8;
    control=0;reject();control=1;
    change_clock=true;reject();change_clock=false;
    assert(weave_mpu_svc_dispatch_native(&layout,(WeaveMpuRange){0x2002fff0,32},&context,WEAVE_MPU_CAP_SHA256)==WeaveMpuSvcInvalidFrame);
    assert(weave_mpu_svc_dispatch_native(&layout,arena,NULL,WEAVE_MPU_CAP_SHA256)==WeaveMpuSvcInvalidFrame);
    assert(calls==1);
    assert(!weave_mpu_svc_bind_current(&layout,arena,3,WEAVE_MPU_CAP_SHA256));
    ipsr=14;primask=0;assert(!weave_mpu_svc_bind_current(&layout,arena,3,WEAVE_MPU_CAP_SHA256));
    primask=1;mapping_valid=false;assert(!weave_mpu_svc_bind_current(&layout,arena,3,WEAVE_MPU_CAP_SHA256));
    mapping_valid=true;assert(!weave_mpu_svc_bind_current(&layout,arena,4,WEAVE_MPU_CAP_SHA256));
    rcc.AHB1ENR=3;
    for(unsigned d=0;d<2;++d)for(unsigned c=0;c<7;++c){
        mock_channels[d][c].CCR=1;
        assert(!weave_mpu_svc_bind_current(&layout,arena,3,WEAVE_MPU_CAP_SHA256));
        mock_channels[d][c].CCR=0;
    }
    assert(weave_mpu_svc_bind_current(&layout,arena,3,WEAVE_MPU_CAP_SHA256));
    assert(!weave_mpu_svc_bind_current(&layout,arena,3,WEAVE_MPU_CAP_SHA256));
    ipsr=11;
    assert(bound(WEAVE_MPU_EXC_RETURN_THREAD_PSP,control,psp));assert(calls==2);
    mapping_valid=false;assert(!bound(WEAVE_MPU_EXC_RETURN_THREAD_PSP,control,psp));
    mapping_valid=true;rcc.AHB1ENR=3;mock_channels[0][0].CCR=1;
    assert(!bound(WEAVE_MPU_EXC_RETURN_THREAD_PSP,control,psp));assert(calls==2);
    puts("Native SVC gate: 14 DMA channels, changing clock, lazy FPU, exception provenance PASS");
}
