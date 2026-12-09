#include "weave_otp_anchor.h"
#include <monocypher-ed25519.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>

static void record(uint8_t* out,const uint8_t scope[32],uint64_t gen,
                   uint8_t digest,const uint8_t sk[64]) {
    memcpy(out,weave_otp_anchor_magic,8);
    memcpy(out+8,scope,32);
    for(unsigned i=0;i<8;++i) out[40+i]=(uint8_t)(gen>>(8*i));
    memset(out+48,digest,32);
    crypto_ed25519_sign(out+80,sk,out,80);
}
typedef struct {
    uint8_t* bytes;
    size_t size, calls, fail_at;
    bool fail_after_write;
} FakeOtp;
static bool program(void* ctx, size_t offset, uint64_t word) {
    FakeOtp* f=ctx;
    assert(!(offset & 7U) && offset+8 <= f->size && word != UINT64_MAX);
    ++f->calls;
    if(f->calls==f->fail_at && !f->fail_after_write) return false;
    for(unsigned j=0;j<8;++j) {
        assert(f->bytes[offset+j]==255);
        f->bytes[offset+j]=(uint8_t)(word>>(8*j));
    }
    return f->calls!=f->fail_at;
}
static void advance_tests(const uint8_t scope[32], const uint8_t pk[32], const uint8_t sk[64]) {
    uint8_t slots[288], r1[144], r2[144], r3[144], bad[144];
    memset(slots,255,sizeof(slots));
    record(r1,scope,1,0x11,sk);record(r2,scope,2,0x22,sk);record(r3,scope,3,0x33,sk);
    FakeOtp f={slots,sizeof(slots),0,0,false};
    WeaveTrustAnchor zero={0}, a,b;
    memcpy(bad,r1,sizeof(bad));bad[90]^=1;
    assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&zero,bad,program,&f,&a)==WeaveTrustRejected && !f.calls);
    assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&zero,r2,program,&f,&a)==WeaveTrustConflict && !f.calls);
    assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&zero,r1,program,&f,&a)==WeaveTrustOk && a.generation==1);
    assert(f.calls>0 && f.calls<=18);
    size_t first_calls=f.calls;
    assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&zero,r1,program,&f,&b)==WeaveTrustOk && f.calls==first_calls);
    assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&zero,r2,program,&f,&b)==WeaveTrustConflict && f.calls==first_calls);
    assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&a,r2,program,&f,&a)==WeaveTrustOk && a.generation==2);
    assert(weave_otp_anchor_verify_digest(slots,sizeof(slots),scope,pk,a.digest)==WeaveTrustOk);
    assert(weave_otp_anchor_verify_digest(slots,sizeof(slots),scope,pk,r1+48)==WeaveTrustRejected);
    assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&a,r3,program,&f,&b)==WeaveTrustUnavailable);
    /* Fault before and after each programming call: no false success and no
     * rollback to the old anchor after a partially programmed slot. */
    for(unsigned after=0;after<2;++after) for(size_t fail=1;fail<=first_calls;++fail) {
        memset(slots,255,sizeof(slots));f.calls=0;f.fail_at=fail;f.fail_after_write=after;
        assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&zero,r1,program,&f,&b)==WeaveTrustRejected);
        WeaveTrustResult observed=weave_otp_anchor_scan(slots,sizeof(slots),scope,pk,&b);
        if(!after && fail==1) assert(observed==WeaveTrustUnavailable);
        else if(after && fail==first_calls) {
            assert(observed==WeaveTrustOk && b.generation==1);
            size_t calls=f.calls;
            assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&zero,r1,program,&f,&b)==WeaveTrustOk && f.calls==calls);
        } else assert(observed==WeaveTrustRejected);
        f.fail_at=0;
        assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&zero,r1,program,&f,&b)==WeaveTrustOk);
        assert(b.generation==1 && !memcmp(slots,r1,sizeof(r1)));
    }
    /* Repeat every failure point with an existing committed generation. No
     * ordinary read may return the prior anchor from an incomplete journal. */
    for(unsigned after=0;after<2;++after) for(size_t fail=1;fail<=first_calls;++fail) {
        memset(slots,255,sizeof(slots)); memcpy(slots,r1,sizeof(r1));
        f.calls=0; f.fail_at=fail; f.fail_after_write=after;
        WeaveTrustAnchor prior;
        assert(weave_otp_anchor_scan(slots,sizeof(slots),scope,pk,&prior)==WeaveTrustOk);
        assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&prior,r2,program,&f,&b)==WeaveTrustRejected);
        WeaveTrustResult observed=weave_otp_anchor_scan(slots,sizeof(slots),scope,pk,&b);
        if(!after && fail==1) assert(observed==WeaveTrustOk && b.generation==1);
        else if(after && fail==first_calls) assert(observed==WeaveTrustOk && b.generation==2);
        else assert(observed==WeaveTrustRejected && !b.generation);
        f.fail_at=0;
        size_t before=f.calls;
        assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&zero,r1,program,&f,&b)!=WeaveTrustOk || (!after && fail==1));
        assert(f.calls==before);
        assert(weave_otp_anchor_advance(slots,sizeof(slots),scope,pk,&prior,r2,program,&f,&b)==WeaveTrustOk);
        assert(b.generation==2 && !memcmp(slots+144,r2,sizeof(r2)));
    }
    /* Wrong signed candidate, missing word inside the written prefix, a
     * corrupt committed slot, partial magic, and later nonempty slot. */
    uint8_t triple[432], different[144];
    record(different,scope,2,0x44,sk);
    f.bytes=triple; f.size=sizeof(triple); f.fail_at=0; f.calls=0;
    WeaveTrustAnchor prior;
    memset(triple,255,sizeof(triple)); memcpy(triple,r1,144);
    assert(weave_otp_anchor_scan(triple,144,scope,pk,&prior)==WeaveTrustOk);
    for(unsigned kind=0;kind<5;++kind) {
        memset(triple+144,255,288); memcpy(triple,r1,144);
        memcpy(triple+152,r2+8,72);
        const uint8_t* candidate=r2;
        if(kind==0) candidate=different;
        if(kind==1) memset(triple+160,255,8);
        if(kind==2) triple[90]^=1;
        if(kind==3) triple[144]=0x57;
        if(kind==4) triple[288+8]=0x12;
        assert(weave_otp_anchor_advance(triple,sizeof(triple),scope,pk,&prior,candidate,program,&f,&b)==WeaveTrustRejected);
        assert(!f.calls);
        assert(weave_otp_anchor_scan(triple,sizeof(triple),scope,pk,&b)==WeaveTrustRejected);
    }
    puts("OTP append: signed compare-and-advance, full journal, idempotence, interrupted write recovery and corruption rejection PASS");
}
int main(void) {
    uint8_t seed[32]={9},sk[64],pk[32],scope[32]={3},other[32]={4};
    crypto_ed25519_key_pair(sk,pk,seed);
    uint8_t slots[3*WEAVE_OTP_ANCHOR_RECORD_SIZE],tmp[sizeof(slots)];
    memset(slots,0xff,sizeof(slots));
    WeaveTrustAnchor a;
    assert(weave_otp_anchor_scan(slots,sizeof(slots),scope,pk,&a)==WeaveTrustUnavailable);
    record(slots,scope,4,0xab,sk);
    assert(weave_otp_anchor_scan(slots,sizeof(slots),scope,pk,&a)==WeaveTrustOk);
    assert(a.generation==4 && a.digest[0]==0xab);
    record(slots+144,scope,5,0xcd,sk);
    assert(weave_otp_anchor_scan(slots,sizeof(slots),scope,pk,&a)==WeaveTrustOk);
    assert(a.generation==5 && a.digest[31]==0xcd);
    assert(weave_otp_anchor_scan(slots,sizeof(slots),other,pk,&a)==WeaveTrustRejected && !a.generation);
    uint8_t wrong[32]={0},seed2[32]={10},sk2[64];
    assert(weave_otp_anchor_scan(slots,sizeof(slots),scope,wrong,&a)==WeaveTrustUnavailable);
    crypto_ed25519_key_pair(sk2,wrong,seed2);
    assert(weave_otp_anchor_scan(slots,sizeof(slots),scope,wrong,&a)==WeaveTrustRejected);
    for(unsigned i=0;i<288;++i) {
        memcpy(tmp,slots,sizeof(tmp));tmp[i]^=1;
        assert(weave_otp_anchor_scan(tmp,sizeof(tmp),scope,pk,&a)==WeaveTrustRejected && !a.generation);
    }
    memcpy(tmp,slots,sizeof(tmp));memset(tmp+144,0xff,144);
    record(tmp+288,scope,5,0xee,sk);
    assert(weave_otp_anchor_scan(tmp,sizeof(tmp),scope,pk,&a)==WeaveTrustRejected);
    memcpy(tmp,slots,sizeof(tmp));tmp[288]=0x57;
    assert(weave_otp_anchor_scan(tmp,sizeof(tmp),scope,pk,&a)==WeaveTrustRejected);
    const uint64_t invalid[]={0,4,5,7,UINT64_MAX};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i) {
        memcpy(tmp,slots,sizeof(tmp));record(tmp+288,scope,invalid[i],0xee,sk);
        assert(weave_otp_anchor_scan(tmp,sizeof(tmp),scope,pk,&a)==WeaveTrustRejected);
    }
    memset(tmp,0xff,sizeof(tmp));record(tmp,scope,UINT64_MAX,0xab,sk);
    record(tmp+144,scope,1,0xcd,sk);
    assert(weave_otp_anchor_scan(tmp,sizeof(tmp),scope,pk,&a)==WeaveTrustRejected);
    assert(weave_otp_anchor_scan(slots,sizeof(slots)-1,scope,pk,&a)==WeaveTrustInvalid);
    assert(weave_otp_anchor_scan(slots,0,scope,pk,&a)==WeaveTrustInvalid);
    advance_tests(scope,pk,sk);
    puts("OTP anchor: actual Ed25519 verification, strict sequence, tampering, gaps, partial writes PASS");
}
