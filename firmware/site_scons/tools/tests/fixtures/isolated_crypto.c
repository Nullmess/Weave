#include "weave_fap_iso_client.h"
/* Compile as freestanding Thumb PIC, soft-float. Package with
 * --capabilities 0x6, --scratch 64 and sign after packaging. The payload
 * checks that SHA-256 is denied and HMAC/HKDF are granted. */
__attribute__((used,section(".text.entry"),noreturn))
void isolated_entry(WeaveFapIsoContext* c) {
    if(c->data_size<64U) weave_fap_iso_exit(c,-1);
    uint8_t* out=(uint8_t*)(uintptr_t)c->data;
    uint32_t caps=0;
    uint8_t hmac_input[29];
    hmac_input[0]=20U;
    for(unsigned i=1;i<=20U;++i) hmac_input[i]=0x0bU;
    hmac_input[21]='H';hmac_input[22]='i';hmac_input[23]=' ';hmac_input[24]='T';
    hmac_input[25]='h';hmac_input[26]='e';hmac_input[27]='r';hmac_input[28]='e';
    if(!weave_fap_iso_capabilities(&caps) || caps!=(WEAVE_MPU_CAP_HMAC_SHA256|WEAVE_MPU_CAP_HKDF_SHA256) ||
       weave_fap_iso_sha256(hmac_input,sizeof(hmac_input),out) ||
       !weave_fap_iso_hmac_sha256(hmac_input,sizeof(hmac_input),out) || out[0]!=0xb0U || out[31]!=0xf7U)
        weave_fap_iso_exit(c,-1);
    uint8_t hkdf_input[47];
    hkdf_input[0]=22U;hkdf_input[1]=13U;
    for(unsigned i=0;i<22U;++i) hkdf_input[2+i]=0x0bU;
    for(unsigned i=0;i<13U;++i) hkdf_input[24+i]=(uint8_t)i;
    for(unsigned i=0;i<10U;++i) hkdf_input[37+i]=(uint8_t)(0xf0U+i);
    bool ok=weave_fap_iso_hkdf_sha256(hkdf_input,sizeof(hkdf_input),out,42U);
    weave_fap_iso_exit(c,ok && out[0]==0x3cU && out[41]==0x65U ? 0 : -1);
}
