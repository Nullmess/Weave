#include "weave_fap_iso_client.h"
/* Compile freestanding, soft-float, no runtime. Put entry at offset zero
 * or pass its offset to pack_isolated_fap.py. Sign after packaging. */
__attribute__((used,section(".text.entry"),noreturn))
void isolated_entry(WeaveFapIsoContext* c) {
    if(c->data_size < 32U || c->ro_size != 3U) weave_fap_iso_exit(c,-1);
    uint8_t* out=(uint8_t*)(uintptr_t)c->data;
    const uint8_t* in=(const uint8_t*)(uintptr_t)c->ro;
    bool ok=weave_fap_iso_sha256(in,3U,out);
    weave_fap_iso_exit(c,ok && out[0]==0xba && out[31]==0xad ? 0 : -1);
}
