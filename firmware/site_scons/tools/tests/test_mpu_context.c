#include "weave_mpu_context.h"
#include "weave_security.h"
#include "weave_deferred.h"
#include <assert.h>
#include <openssl/sha.h>
#include <stdio.h>
#include <string.h>

#define BASE UINT32_C(0x20000000)
static const WeaveMpuRange arena = {BASE, 0x10000};
static const WeaveMpuLayout layout = {{BASE,4096},{BASE+0x1000,1024},
    {BASE+0x2000,2048},{BASE+0x3000,1024}};
static uint8_t memory[0x10000];
static unsigned reads, writes;
static bool read_mem(void* ctx, uint32_t a, void* out, size_t n) {
    (void)ctx; assert(a>=BASE && (uint64_t)a+n<=BASE+sizeof(memory));
    ++reads; memcpy(out,memory+a-BASE,n); return true;
}
static bool write_mem(void* ctx, uint32_t a, const void* in, size_t n) {
    (void)ctx; assert(a>=BASE && (uint64_t)a+n<=BASE+sizeof(memory));
    ++writes; memcpy(memory+a-BASE,in,n); return true;
}
static bool hash(const uint8_t* in,size_t n,uint8_t out[32]) { return SHA256(in,n,out)!=NULL; }
static const WeaveMpuCallBackend backend={NULL,read_mem,write_mem,hash,WEAVE_MPU_CAP_SHA256,NULL,NULL,NULL};
static void put32(uint32_t a,uint32_t v){memcpy(memory+a-BASE,&v,4);}
static WeaveMpuSvcContext fixture(void){
    memset(memory,0,sizeof(memory)); reads=writes=0;
    WeaveMpuSvcContext c={WEAVE_MPU_EXC_RETURN_THREAD_PSP,3,BASE+0x3100};
    put32(c.frame_address,BASE+0x2000);
    put32(c.frame_address+24,BASE+0x102);
    put32(c.frame_address+28,1U<<24);
    memory[0x100]=WEAVE_MPU_SVC_NUMBER; memory[0x101]=0xdf;
    memcpy(memory+0x1000,"abc",3);
    WeaveMpuCall req={WEAVE_MPU_CALL_SHA256,BASE+0x1000,3,BASE+0x2100,32};
    memcpy(memory+0x2000,&req,sizeof(req)); return c;
}
/* Link the real firmware KDF implementation, not a success-only stub. */
void weave_security_wipe(void* data,size_t n) {volatile uint8_t* p=data;while(n--) *p++=0;}
static void crypto_caps(void){
    const uint8_t expected_hmac[32]={0xb0,0x34,0x4c,0x61,0xd8,0xdb,0x38,0x53,0x5c,0xa8,0xaf,0xce,0xaf,0x0b,0xf1,0x2b,0x88,0x1d,0xc2,0x00,0xc9,0x83,0x3d,0xa7,0x26,0xe9,0x37,0x6c,0x2e,0x32,0xcf,0xf7};
    const uint8_t expected_hkdf[42]={0x3c,0xb2,0x5f,0x25,0xfa,0xac,0xd5,0x7a,0x90,0x43,0x4f,0x64,0xd0,0x36,0x2f,0x2a,0x2d,0x2d,0x0a,0x90,0xcf,0x1a,0x5a,0x4c,0x5d,0xb0,0x2d,0x56,0xec,0xc4,0xc5,0xbf,0x34,0x00,0x72,0x08,0xd5,0xb8,0x87,0x18,0x58,0x65};
    WeaveMpuCallBackend b=backend;b.capabilities=WEAVE_MPU_CAP_ALL;b.hmac=weave_security_hmac_sha256;b.hkdf=weave_security_hkdf_sha256;
    WeaveMpuSvcContext c=fixture();WeaveMpuCall req={WEAVE_MPU_CALL_HMAC_SHA256,BASE+0x1000,29,BASE+0x2100,32};
    memory[0x1000]=20;memset(memory+0x1001,0x0b,20);memcpy(memory+0x1015,"Hi There",8);memcpy(memory+0x2000,&req,sizeof(req));
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&!memcmp(memory+0x2100,expected_hmac,32));
    memset(memory+0x2100,0xa5,64);writes=0;assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&backend)&&!writes&&memory[0x2100]==0xa5);
    b.capabilities=WEAVE_MPU_CAP_ALL;memory[0x1000]=255;assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&!writes);
    req=(WeaveMpuCall){WEAVE_MPU_CALL_HKDF_SHA256,BASE+0x1000,47,BASE+0x2100,42};memcpy(memory+0x2000,&req,sizeof(req));
    memory[0x1000]=22;memory[0x1001]=13;memset(memory+0x1002,0x0b,22);
    for(unsigned i=0;i<13;i++)memory[0x1018+i]=(uint8_t)i;
    for(unsigned i=0;i<10;i++)memory[0x1025+i]=(uint8_t)(0xf0+i);
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&!memcmp(memory+0x2100,expected_hkdf,42));
    writes=0;req.output_size=65;memcpy(memory+0x2000,&req,sizeof(req));assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&!writes);
    req.output_size=42;req.output=c.frame_address+4;memcpy(memory+0x2000,&req,sizeof(req));assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&!writes);
    req.output=BASE+0x2100;memcpy(memory+0x2000,&req,sizeof(req));memory[0x1001]=255;assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&!writes);
    req=(WeaveMpuCall){WEAVE_MPU_CALL_CAPABILITIES,0,0,BASE+0x2100,4};memcpy(memory+0x2000,&req,sizeof(req));
    b.capabilities=WEAVE_MPU_CAP_ALL;b.hkdf=NULL;assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&memory[0x2100]==3&&memory[0x2101]==0);
    b.capabilities=0;assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&memory[0x2100]==0);
    b.capabilities=4096;writes=0;assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&!writes);
    puts("WVI2 SVC: RFC 4231 HMAC, RFC 5869 HKDF, deny-by-default, missing services and frame protection PASS");
}
static unsigned serviced;
static bool transport_status(uint32_t* value){
    uint8_t reply[8]; const uint8_t req[4]={1,0,0,0};
    assert(weave_deferred_svc(WEAVE_MPU_CALL_DEFER_POLL,NULL,reply));
    assert(reply[0]==WEAVE_MPU_DEFER_PENDING && reply[4]==0);
    assert(!weave_deferred_svc(WEAVE_MPU_CALL_DEFER_SUBMIT,req,NULL));
    serviced++; *value=2; return true;
}
static void deferred(void){
    WeaveMpuCallBackend b=backend; b.capabilities=WEAVE_MPU_CAP_NETWORK_STATUS;b.deferred=weave_deferred_svc;
    WeaveMpuSvcContext c=fixture();
    WeaveMpuCall submit={WEAVE_MPU_CALL_DEFER_SUBMIT,BASE+0x1000,4,0,0};
    WeaveMpuCall poll={WEAVE_MPU_CALL_DEFER_POLL,0,0,BASE+0x2100,8};
    put32(BASE+0x1000,WEAVE_MPU_DEFER_NETWORK_STATUS);
    memcpy(memory+0x2000,&submit,sizeof(submit));
    assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    assert(weave_deferred_begin()&&!weave_deferred_begin());
    assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&backend));
    put32(BASE+0x1000,2);assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    put32(BASE+0x1000,1);assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    put32(BASE+0x1000,99); /* no user pointer or deferred re-read */
    memcpy(memory+0x2000,&poll,sizeof(poll));
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&memory[0x2100]==WEAVE_MPU_DEFER_PENDING);
    weave_deferred_service(transport_status);assert(serviced==1);
    poll.output=c.frame_address+4;memcpy(memory+0x2000,&poll,sizeof(poll));
    assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    poll.output=BASE+0x2100;memcpy(memory+0x2000,&poll,sizeof(poll));
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&memory[0x2100]==WEAVE_MPU_DEFER_DONE&&memory[0x2104]==2);
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&memory[0x2104]==2);
    put32(BASE+0x1000,1);memcpy(memory+0x2000,&submit,sizeof(submit));
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b));weave_deferred_service(NULL);
    memcpy(memory+0x2000,&poll,sizeof(poll));assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&memory[0x2100]==WEAVE_MPU_DEFER_FAILED&&memory[0x2104]==0);
    memcpy(memory+0x2000,&submit,sizeof(submit));assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    weave_deferred_end();weave_deferred_service(transport_status);assert(serviced==1);
    assert(weave_deferred_begin());memcpy(memory+0x2000,&poll,sizeof(poll));
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&memory[0x2100]==WEAVE_MPU_DEFER_IDLE&&memory[0x2104]==0);
    weave_deferred_end();
    puts("Deferred SVC: permissions, copy-on-submit, busy, running, protected frame, repeatable poll, failure and reset PASS");
}
static bool net_released(void){return true;}
static uint32_t net_start(uint32_t operation,const WeaveDeferredNetRequest* request){
    assert(operation==WEAVE_MPU_CALL_NET_HTTP&&!strcmp(request->target,"https://example.org"));
    return 7U;
}
static void network_caps(void){
    WeaveMpuCallBackend b=backend; b.deferred=weave_deferred_svc;
    WeaveMpuSvcContext c=fixture();
    WeaveDeferredNetRequest request={.target="https://example.org"};
    memcpy(memory+0x1000,&request,sizeof(request));
    WeaveMpuCall call={WEAVE_MPU_CALL_NET_HTTP,BASE+0x1000,sizeof(request),0,0};
    memcpy(memory+0x2000,&call,sizeof(call));
    assert(weave_deferred_begin());
    b.capabilities=WEAVE_MPU_CAP_SOCKET;assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    b.capabilities=WEAVE_MPU_CAP_HTTP;assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    memset(memory+0x1000,0,sizeof(request));
    weave_deferred_network_service(net_start,net_released);
    call=(WeaveMpuCall){WEAVE_MPU_CALL_NET_POLL,0,0,BASE+0x2100,64};
    memcpy(memory+0x2000,&call,sizeof(call));
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&memory[0x2100]==WEAVE_MPU_DEFER_FAILED&&memory[0x2104]==7);
    call.output=c.frame_address;memcpy(memory+0x2000,&call,sizeof(call));
    assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    call=(WeaveMpuCall){WEAVE_MPU_CALL_NET_CANCEL,0,0,0,0};memcpy(memory+0x2000,&call,sizeof(call));
    b.capabilities=WEAVE_MPU_CAP_NETWORK_STATUS;assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    b.capabilities=WEAVE_MPU_CAP_HTTP;assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    weave_deferred_network_service(NULL,net_released);
    assert(weave_deferred_network_finish(net_released));weave_deferred_end();
    puts("Network SVC: signed per-service permissions, copy-on-submit, frame protection and cancellation PASS");
}
static void local_caps(void){
    WeaveMpuCallBackend b=backend; b.deferred=weave_deferred_svc;
    WeaveMpuSvcContext c=fixture();
    WeaveLocalCommand command={.action=WeaveLocalBegin,.operation=WeaveCryptoRandom,.size=sizeof(WeaveLocalArgs)};
    memcpy(memory+0x1000,&command,sizeof(command));
    WeaveMpuCall call={WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalSubmit),BASE+0x1000,sizeof(command),0,0};
    memcpy(memory+0x2000,&call,sizeof(call));
    assert(weave_deferred_begin());
    b.capabilities=WEAVE_MPU_CAP_VAULT;assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    b.capabilities=WEAVE_MPU_CAP_CRYPTO;assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    call=(WeaveMpuCall){WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalPoll),BASE+0x1000,4,BASE+0x2100,64};
    put32(BASE+0x1000,0);memcpy(memory+0x2000,&call,sizeof(call));
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b)&&memory[0x2100]==WEAVE_LOCAL_STAGING);
    call.output=c.frame_address;memcpy(memory+0x2000,&call,sizeof(call));
    assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    call=(WeaveMpuCall){WEAVE_LOCAL_CALL(WeaveLocalVault,WeaveLocalCancel),0,0,0,0};
    memcpy(memory+0x2000,&call,sizeof(call));b.capabilities=WEAVE_MPU_CAP_LOCAL;
    assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&b));
    call.operation=WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalCancel);memcpy(memory+0x2000,&call,sizeof(call));
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&b));weave_deferred_end();
    puts("Local SVC: signed group separation, frame protection and cancel PASS");
}
static void reject(WeaveMpuSvcContext c){assert(!weave_mpu_svc_dispatch(&layout,arena,&c,&backend));assert(!writes);}
int main(void){
    deferred();
    network_caps();
    local_caps();
    WeaveMpuLayout planned;
    uint32_t needs[4]={3500,0,1500,900};
    assert(weave_mpu_plan_layout(arena,needs,&planned));
    assert(planned.code.size==4096 && planned.readonly.size==32 && planned.data.size==2048 && planned.stack.size==1024);
    assert(weave_mpu_layout_valid(&planned,arena));
    assert(planned.code.base==BASE && planned.data.base==BASE+4096 && planned.stack.base==BASE+6144);
    assert(weave_mpu_plan_layout((WeaveMpuRange){BASE+8,0xfff8},needs,&planned));
    assert(!weave_mpu_plan_layout((WeaveMpuRange){BASE,4096},needs,&planned));
    assert(!planned.code.size && !planned.stack.size);
    needs[0]=0;assert(!weave_mpu_plan_layout(arena,needs,&planned));
    needs[0]=UINT32_MAX;assert(!weave_mpu_plan_layout(arena,needs,&planned));
    needs[0]=3500;needs[3]=0;assert(!weave_mpu_plan_layout(arena,needs,&planned));
    needs[3]=900;assert(!weave_mpu_plan_layout((WeaveMpuRange){UINT32_MAX-31,64},needs,&planned));
    for(uint32_t n=1;n<=4096;n+=17){
        needs[0]=n;needs[1]=n/3;needs[2]=n/2;needs[3]=n;
        assert(weave_mpu_plan_layout(arena,needs,&planned));
        assert(weave_mpu_layout_valid(&planned,arena));
        assert(planned.code.size>=n && planned.stack.size>=n);
    }
    WeaveMpuSvcContext c=fixture();
    uint8_t digest[32],frame[32]; SHA256((const uint8_t*)"abc",3,digest);
    memcpy(frame,memory+0x3100,32);
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&backend));
    assert(writes==1 && !memcmp(digest,memory+0x2100,32) && !memcmp(frame,memory+0x3100,32));
    c=fixture(); c.exc_return=0xfffffff9; reject(c); assert(!reads);
    c=fixture(); c.exc_return=0xffffffed; c.control=7; assert(weave_mpu_svc_dispatch(&layout,arena,&c,&backend));
    c=fixture(); c.control=2; reject(c); assert(!reads);
    c=fixture(); c.control=7; reject(c); assert(!reads);
    c=fixture(); c.frame_address=BASE+0x2000; reject(c); assert(!reads);
    c=fixture(); c.frame_address+=4; reject(c); assert(!reads);
    c=fixture(); c.frame_address=BASE+0x3000; reject(c); assert(!reads);
    c=fixture(); put32(BASE+0x200c,BASE+0x3000); reject(c);
    c=fixture(); c.frame_address=BASE+0x33f0; reject(c); assert(!reads);
    c=fixture(); put32(c.frame_address+24,BASE+0x1001);reject(c);
    c=fixture(); put32(c.frame_address+24,BASE+0x1000);reject(c);
    c=fixture(); put32(c.frame_address+24,BASE);reject(c);
    c=fixture(); put32(c.frame_address+28,0);reject(c);
    c=fixture(); put32(c.frame_address+28,(1U<<24)|11);reject(c);
    c=fixture(); memory[0x100]=100;reject(c);
    c=fixture(); memory[0x101]=0xbe;reject(c);
    c=fixture(); put32(BASE+0x200c,c.frame_address);reject(c);
    c=fixture(); put32(BASE+0x200c,c.frame_address-16);reject(c);
    c=fixture(); put32(c.frame_address+28,(1U<<24)|(1U<<9));
    put32(BASE+0x200c,c.frame_address+32);reject(c); /* alignment pad */
    c=fixture(); put32(c.frame_address+28,(1U<<24)|(1U<<9));
    put32(BASE+0x200c,c.frame_address+36);
    assert(weave_mpu_svc_dispatch(&layout,arena,&c,&backend) && writes==1);
    c=fixture(); memcpy(memory+0x33e0,memory+0x3100,32); c.frame_address=BASE+0x33e0;
    put32(c.frame_address+28,(1U<<24)|(1U<<9));reject(c);
    c=fixture(); put32(c.frame_address,0x40000000);reject(c);
    /* Extended frame is 104 bytes: no output may touch FP context or pad. */
    c=fixture(); c.exc_return=WEAVE_MPU_EXC_RETURN_THREAD_PSP_FPU; c.control=7;
    put32(BASE+0x200c,c.frame_address+40);reject(c);
    c=fixture(); c.exc_return=WEAVE_MPU_EXC_RETURN_THREAD_PSP_FPU; c.control=7;
    put32(c.frame_address+28,(1U<<24)|(1U<<9));
    put32(BASE+0x200c,c.frame_address+104);reject(c);
    c=fixture(); c.exc_return=WEAVE_MPU_EXC_RETURN_THREAD_PSP_FPU; c.control=7;
    c.frame_address=BASE+0x33a0;reject(c);assert(!reads);
    c=fixture(); c.exc_return=WEAVE_MPU_EXC_RETURN_THREAD_PSP_FPU; c.control=7;
    memcpy(memory+0x3398,memory+0x3100,32);c.frame_address=BASE+0x3398;
    put32(c.frame_address+28,(1U<<24)|(1U<<9));reject(c);
    c=fixture(); c.exc_return=WEAVE_MPU_EXC_RETURN_THREAD_PSP_FPU; c.control=7;
    uint8_t saved[104];memcpy(saved,memory+0x3100,sizeof(saved));
    assert(weave_mpu_svc_complete(&layout,arena,&c,&backend)==WeaveMpuSvcCompleted);
    uint32_t rv;memcpy(&rv,memory+0x3100,4);assert(rv==1 && writes==2);
    assert(!memcmp(saved+4,memory+0x3104,sizeof(saved)-4));
    c=fixture();put32(BASE+0x200c,c.frame_address+4);
    memcpy(saved,memory+0x3100,32);
    assert(weave_mpu_svc_complete(&layout,arena,&c,&backend)==WeaveMpuSvcRejected);
    memcpy(&rv,memory+0x3100,4);assert(!rv && writes==1);
    assert(!memcmp(saved+4,memory+0x3104,28));
    c=fixture();memory[0x101]=0xbe;
    assert(weave_mpu_svc_complete(&layout,arena,&c,&backend)==WeaveMpuSvcInvalidFrame && !writes);
    crypto_caps();
    puts("MPU context: aligned arena planning, basic/extended PSP frames, SVC opcode, privilege, result and frame write exclusion PASS");
}
