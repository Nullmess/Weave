#pragma once
#include "weave_fap_restricted.h"
#include "../../applications/services/weave/weave_deferred.h"

/* Include only in a separately compiled, freestanding Thumb PIC payload.
 * No Furi/FreeRTOS calls, runtime, FPU or dynamic linking is available. */
#if defined(__arm__) || defined(__thumb__)
typedef struct {
    uint32_t operation, input, input_size, output, output_size;
} WeaveFapIsoCall;
static inline bool weave_fap_iso_call(uint32_t operation,const void* input,uint32_t size,void* output,uint32_t out_size) {
    WeaveFapIsoCall call={operation,(uint32_t)(uintptr_t)input,size,(uint32_t)(uintptr_t)output,out_size};
    register uint32_t r0 __asm("r0")=(uint32_t)(uintptr_t)&call;
    __asm volatile("svc #127" : "+r"(r0) : : "memory", "cc");
    return r0==1U;
}
static inline bool weave_fap_iso_sha256(const void* input,uint32_t size,uint8_t output[32]) {
    return weave_fap_iso_call(WEAVE_MPU_CALL_SHA256,input,size,output,32U);
}
/* Packed input: one key-length byte followed by key and message. */
static inline bool weave_fap_iso_hmac_sha256(const void* packed,uint32_t size,uint8_t output[32]) {
    return weave_fap_iso_call(WEAVE_MPU_CALL_HMAC_SHA256,packed,size,output,32U);
}
/* Packed input: IKM length, salt length, IKM, salt, info. Output 1..64 bytes. */
static inline bool weave_fap_iso_hkdf_sha256(const void* packed,uint32_t size,void* output,uint32_t out_size) {
    return weave_fap_iso_call(WEAVE_MPU_CALL_HKDF_SHA256,packed,size,output,out_size);
}
static inline bool weave_fap_iso_capabilities(uint32_t* output) {
    return weave_fap_iso_call(WEAVE_MPU_CALL_CAPABILITIES,NULL,0,output,sizeof(*output));
}
/* One outstanding request. Transport values: 0 none, 1 BLE, 2 USB. */
typedef struct { uint32_t state, value; } WeaveFapIsoDeferredReply;
static inline bool weave_fap_iso_network_status_submit(void) {
    const uint32_t request=WEAVE_MPU_DEFER_NETWORK_STATUS;
    return weave_fap_iso_call(WEAVE_MPU_CALL_DEFER_SUBMIT,&request,sizeof(request),NULL,0);
}
static inline bool weave_fap_iso_deferred_poll(WeaveFapIsoDeferredReply* reply) {
    return weave_fap_iso_call(WEAVE_MPU_CALL_DEFER_POLL,NULL,0,reply,sizeof(*reply));
}
static inline bool weave_fap_iso_http_submit(const WeaveDeferredNetRequest* request) {
    return weave_fap_iso_call(WEAVE_MPU_CALL_NET_HTTP,request,sizeof(*request),NULL,0);
}
static inline bool weave_fap_iso_socket_submit(const WeaveDeferredNetRequest* request) {
    return weave_fap_iso_call(WEAVE_MPU_CALL_NET_SOCKET,request,sizeof(*request),NULL,0);
}
static inline bool weave_fap_iso_network_poll(WeaveDeferredNetReply* reply) {
    return weave_fap_iso_call(WEAVE_MPU_CALL_NET_POLL,NULL,0,reply,sizeof(*reply));
}
static inline bool weave_fap_iso_network_poll_at(uint32_t offset,WeaveDeferredNetReply* reply) {
    return weave_fap_iso_call(WEAVE_MPU_CALL_NET_POLL,&offset,sizeof(offset),reply,sizeof(*reply));
}
/* Cancels all outstanding requests and closes sockets owned by this FAP. */
static inline bool weave_fap_iso_network_cancel(void) {
    return weave_fap_iso_call(WEAVE_MPU_CALL_NET_CANCEL,NULL,0,NULL,0);
}
static inline bool weave_fap_iso_local_submit(WeaveLocalGroup group,const WeaveLocalCommand* cmd) {
    return weave_fap_iso_call(WEAVE_LOCAL_CALL(group,WeaveLocalSubmit),cmd,sizeof(*cmd),NULL,0);
}
static inline bool weave_fap_iso_local_poll(WeaveLocalGroup group,uint32_t offset,WeaveLocalReply* reply) {
    return weave_fap_iso_call(WEAVE_LOCAL_CALL(group,WeaveLocalPoll),&offset,sizeof(offset),reply,sizeof(*reply));
}
/* For an outstanding crypto operation, true accepts cancellation; continue
 * polling until FAILED with WEAVE_LOCAL_CANCELLED. A durable storage commit
 * returns false to CANCEL and completes with its original status. */
static inline bool weave_fap_iso_local_cancel(WeaveLocalGroup group) {
    return weave_fap_iso_call(WEAVE_LOCAL_CALL(group,WeaveLocalCancel),NULL,0,NULL,0);
}
static inline __attribute__((__noreturn__)) void weave_fap_iso_exit(WeaveFapIsoContext* c, int32_t result) {
    c->result=result;
    __asm volatile("dmb" ::: "memory");
    c->completion=WEAVE_FAP_ISO_DONE;
    for(;;) __asm volatile("nop");
}
#endif
