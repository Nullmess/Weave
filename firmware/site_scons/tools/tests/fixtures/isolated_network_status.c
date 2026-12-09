#include "weave_fap_iso_client.h"
/* Freestanding Thumb PIC, soft-float, signed with --capabilities 0x8. */
__attribute__((used,section(".text.entry"),noreturn))
void isolated_entry(WeaveFapIsoContext* c) {
    uint32_t caps=0;
    WeaveFapIsoDeferredReply reply;
    if(!weave_fap_iso_capabilities(&caps) || caps!=WEAVE_MPU_CAP_NETWORK_STATUS ||
       !weave_fap_iso_network_status_submit()) weave_fap_iso_exit(c,-1);
    do {
        if(!weave_fap_iso_deferred_poll(&reply)) weave_fap_iso_exit(c,-1);
    } while(reply.state==WEAVE_MPU_DEFER_PENDING);
    weave_fap_iso_exit(c,reply.state==WEAVE_MPU_DEFER_DONE && reply.value<=2U ? (int32_t)reply.value : -1);
}
