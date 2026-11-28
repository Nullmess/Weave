#include "weave_hardware_policy.h"

static bool equal_anchor(const WeaveTrustAnchor* a, const WeaveTrustAnchor* b) {
    unsigned diff = 0;
    for(size_t i = 0; i < WEAVE_TRUST_DIGEST_SIZE; ++i) diff |= a->digest[i] ^ b->digest[i];
    return a->generation == b->generation && diff == 0;
}
static bool backend_valid(const WeaveTrustBackend* b) {
    return b && b->read && b->authenticate && b->advance;
}
WeaveTrustResult weave_trust_verify(const WeaveTrustBackend* b, const uint8_t scope[32],
                                  const WeaveTrustAnchor* candidate) {
    if(!scope || !candidate) return WeaveTrustInvalid;
    if(!backend_valid(b)) return WeaveTrustUnavailable;
    WeaveTrustAnchor current = {0};
    if(!b->read(b->context, scope, &current)) return WeaveTrustUnavailable;
    if(!equal_anchor(&current, candidate) || !b->authenticate(b->context, scope, candidate))
        return WeaveTrustRejected;
    return WeaveTrustOk;
}
WeaveTrustResult weave_trust_commit(const WeaveTrustBackend* b, const uint8_t scope[32],
                                  const WeaveTrustAnchor* candidate) {
    if(!scope || !candidate) return WeaveTrustInvalid;
    if(!backend_valid(b)) return WeaveTrustUnavailable;
    WeaveTrustAnchor current = {0};
    if(!b->read(b->context, scope, &current)) return WeaveTrustUnavailable;
    if(!b->authenticate(b->context, scope, &current) ||
       !b->authenticate(b->context, scope, candidate)) return WeaveTrustRejected;
    if(equal_anchor(&current, candidate)) return WeaveTrustOk; /* idempotent recovery */
    if(current.generation == UINT64_MAX || candidate->generation != current.generation + 1U)
        return WeaveTrustRejected;
    if(!b->advance(b->context, scope, &current, candidate)) return WeaveTrustConflict;
    WeaveTrustAnchor confirmed = {0};
    if(!b->read(b->context, scope, &confirmed)) return WeaveTrustUnavailable;
    return equal_anchor(&confirmed, candidate) ? WeaveTrustOk : WeaveTrustConflict;
}

static uint64_t end(WeaveMpuRange r) { return (uint64_t)r.base + r.size; }
static bool valid_range(WeaveMpuRange r) {
    return r.size && end(r) <= (UINT64_C(1) << 32);
}
static bool contained(WeaveMpuRange outer, WeaveMpuRange inner) {
    return valid_range(outer) && valid_range(inner) && inner.base >= outer.base &&
           end(inner) <= end(outer);
}
static bool aligned_region(WeaveMpuRange r) {
    return valid_range(r) && r.size >= 32U && !(r.size & (r.size - 1U)) &&
           !(r.base & (r.size - 1U));
}
static bool overlap(WeaveMpuRange a, WeaveMpuRange b) {
    return (uint64_t)a.base < end(b) && (uint64_t)b.base < end(a);
}
bool weave_mpu_layout_valid(const WeaveMpuLayout* layout, WeaveMpuRange arena) {
    if(!layout || !valid_range(arena)) return false;
    const WeaveMpuRange ranges[] = {layout->code, layout->readonly, layout->data, layout->stack};
    for(size_t i = 0; i < 4; ++i) {
        if(!aligned_region(ranges[i]) || !contained(arena, ranges[i])) return false;
        for(size_t j = 0; j < i; ++j) if(overlap(ranges[i], ranges[j])) return false;
    }
    return true;
}
bool weave_mpu_buffer_valid(const WeaveMpuLayout* l, uint32_t addr, size_t len, bool write) {
    if(!l || !len || len > UINT32_MAX) return false;
    const WeaveMpuRange buffer = {addr, (uint32_t)len};
    /* Only call with a previously validated, immutable layout. No code pointers. */
    return contained(l->data, buffer) ||
           (contained(l->stack, buffer) &&
            (uint64_t)addr >= (uint64_t)l->stack.base + WEAVE_MPU_STACK_GUARD_SIZE) ||
           (!write && contained(l->readonly, buffer));
}

bool weave_mpu_encode_layout(const WeaveMpuLayout* l, WeaveMpuRange arena,
    unsigned first, unsigned region_count, uint32_t occupied,
    WeaveMpuRegionRegisters out[4]) {
    if(!out) return false;
    for(size_t i = 0; i < 4; ++i) out[i] = (WeaveMpuRegionRegisters){0, 0};
    /* ARMv7-M RBAR region selector has four bits. Check without overflow. */
    if(region_count < 4U || region_count > 16U || first > region_count - 4U ||
       (occupied & (UINT32_C(15) << first)) || !weave_mpu_layout_valid(l, arena)) return false;
    const WeaveMpuRange ranges[] = {l->code, l->readonly, l->data, l->stack};
    for(unsigned i = 0; i < 4; ++i) {
        unsigned exponent = 0;
        for(uint32_t size = ranges[i].size; size > 1U; size >>= 1) ++exponent;
        /* RBAR.VALID=1; normal SRAM, TEX=0/C=1/B=1/S=1, no subregion
         * disabling. AP=0b110 read-only or 0b011 read-write, XN except code. */
        out[i].rbar = ranges[i].base | UINT32_C(0x10) | (first + i);
        out[i].rasr = UINT32_C(1) | ((exponent - 1U) << 1) |
                      (UINT32_C(7) << 16) | ((i < 2U ? UINT32_C(6) : UINT32_C(3)) << 24) |
                      (i == 0U ? 0U : UINT32_C(1) << 28);
    }
    return true;
}

bool weave_mpu_encode_task_layout(const WeaveMpuLayout* l, WeaveMpuRange arena,
    unsigned first, unsigned region_count, uint32_t occupied,
    WeaveMpuRegionRegisters out[WEAVE_MPU_TASK_REGION_COUNT]) {
    if(!out) return false;
    for(unsigned i=0;i<WEAVE_MPU_TASK_REGION_COUNT;++i) out[i]=(WeaveMpuRegionRegisters){0};
    if(region_count<WEAVE_MPU_TASK_REGION_COUNT || region_count>16U ||
       first>region_count-WEAVE_MPU_TASK_REGION_COUNT || !l ||
       l->stack.size<128U || (occupied & (UINT32_C(31)<<first))) return false;
    if(!weave_mpu_encode_layout(l,arena,first,region_count,occupied,out)) return false;
    out[4].rbar=l->stack.base | UINT32_C(0x10) | (first+4U);
    /* AP=5 (privileged read-only, user no access), XN, 32-byte region. */
    out[4].rasr=UINT32_C(0x15070009);
    return true;
}

static void wipe_bytes(void* p, size_t size) {
    volatile uint8_t* bytes = p;
    while(size--) *bytes++ = 0;
}
/* HMAC: [key length:u8][key][message]. HKDF: [IKM length:u8]
 * [salt length:u8][IKM][salt][info]. All byte lengths are bounded by 256.
 * Capability query returns the signed, implemented mask as a LE u32. */
bool weave_mpu_dispatch_call(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    uint32_t request, const WeaveMpuCallBackend* backend) {
    if(!backend || !backend->copy_from || !backend->copy_to ||
       (backend->capabilities & ~WEAVE_MPU_CAP_ALL) ||
       !weave_mpu_layout_valid(layout, arena) || (request & 3U) ||
       !weave_mpu_buffer_valid(layout, request, sizeof(WeaveMpuCall), false)) return false;
    WeaveMpuCall call = {0};
    if(!backend->copy_from(backend->context, request, &call, sizeof(call))) return false;
    uint32_t available=backend->capabilities;
    if(!backend->sha256) available &= ~WEAVE_MPU_CAP_SHA256;
    if(!backend->hmac) available &= ~WEAVE_MPU_CAP_HMAC_SHA256;
    if(!backend->hkdf) available &= ~WEAVE_MPU_CAP_HKDF_SHA256;
    if(!backend->deferred) available &= ~(WEAVE_MPU_CAP_NETWORK_STATUS | WEAVE_MPU_CAP_NETWORK_IO | WEAVE_MPU_CAP_LOCAL);
    uint32_t required=0;
    switch(call.operation) {
    case WEAVE_MPU_CALL_SHA256:
        required=WEAVE_MPU_CAP_SHA256;
        if(call.output_size!=32U) return false;
        break;
    case WEAVE_MPU_CALL_HMAC_SHA256:
        required=WEAVE_MPU_CAP_HMAC_SHA256;
        if(call.input_size<1U || call.output_size!=32U) return false;
        break;
    case WEAVE_MPU_CALL_HKDF_SHA256:
        required=WEAVE_MPU_CAP_HKDF_SHA256;
        if(call.input_size<3U || !call.output_size || call.output_size>64U) return false;
        break;
    case WEAVE_MPU_CALL_DEFER_SUBMIT:
        required=WEAVE_MPU_CAP_NETWORK_STATUS;
        if(call.input_size!=4U || call.output || call.output_size) return false;
        break;
    case WEAVE_MPU_CALL_DEFER_POLL:
        required=WEAVE_MPU_CAP_NETWORK_STATUS;
        if(call.input || call.input_size || call.output_size!=WEAVE_MPU_DEFER_REPLY_SIZE) return false;
        break;
    case WEAVE_MPU_CALL_NET_HTTP:
    case WEAVE_MPU_CALL_NET_SOCKET:
        required=call.operation==WEAVE_MPU_CALL_NET_HTTP?WEAVE_MPU_CAP_HTTP:WEAVE_MPU_CAP_SOCKET;
        if(call.input_size!=WEAVE_MPU_NET_REQUEST_SIZE || call.output || call.output_size) return false;
        break;
    case WEAVE_MPU_CALL_NET_POLL:
        required=WEAVE_MPU_CAP_NETWORK_IO;
        if((call.input_size!=0U && call.input_size!=4U) || call.output_size!=WEAVE_MPU_NET_REPLY_SIZE) return false;
        break;
    case WEAVE_MPU_CALL_NET_CANCEL:
        required=WEAVE_MPU_CAP_NETWORK_IO;
        if(call.input || call.input_size || call.output || call.output_size) return false;
        break;
    case WEAVE_MPU_CALL_CAPABILITIES:
        if(call.input || call.input_size || call.output_size!=4U) return false;
        break;
    default:
        if(call.operation<WEAVE_MPU_CALL_LOCAL_FIRST || call.operation>WEAVE_MPU_CALL_LOCAL_LAST) return false;
        const uint32_t local=call.operation-WEAVE_MPU_CALL_LOCAL_FIRST;
        required=UINT32_C(1)<<(6U+local/3U);
        if(local%3U==0U) {
            if(call.input_size!=WEAVE_MPU_LOCAL_COMMAND_SIZE || call.output || call.output_size) return false;
        } else if(local%3U==1U) {
            if(call.input_size!=4U || call.output_size!=WEAVE_MPU_LOCAL_REPLY_SIZE) return false;
        } else if(call.input || call.input_size || call.output || call.output_size) return false;
        break;
    }
    if((required && !(available & required)) || call.input_size>WEAVE_MPU_CALL_MAX_INPUT ||
       (call.input_size && !weave_mpu_buffer_valid(layout,call.input,call.input_size,false)) ||
       (!call.input_size && call.input) ||
       (call.output_size && !weave_mpu_buffer_valid(layout,call.output,call.output_size,true))) return false;
    uint8_t input[WEAVE_MPU_CALL_MAX_INPUT]={0}, output[64]={0};
    bool ok=false;
    if(call.input_size && !backend->copy_from(backend->context,call.input,input,call.input_size)) goto done;
    switch(call.operation) {
    case WEAVE_MPU_CALL_SHA256:
        ok=backend->sha256(input,call.input_size,output); break;
    case WEAVE_MPU_CALL_HMAC_SHA256: {
        size_t key=input[0];
        if(key<=call.input_size-1U)
            ok=backend->hmac(input+1,key,input+1+key,call.input_size-1U-key,output);
        break;
    }
    case WEAVE_MPU_CALL_HKDF_SHA256: {
        size_t key=input[0], salt=input[1];
        if(key && key+salt<=call.input_size-2U)
            ok=backend->hkdf(input+2,key,input+2+key,salt,input+2+key+salt,
                call.input_size-2U-key-salt,output,call.output_size);
        break;
    }
    case WEAVE_MPU_CALL_DEFER_SUBMIT:
    case WEAVE_MPU_CALL_DEFER_POLL:
    case WEAVE_MPU_CALL_NET_HTTP:
    case WEAVE_MPU_CALL_NET_SOCKET:
    case WEAVE_MPU_CALL_NET_POLL:
    case WEAVE_MPU_CALL_NET_CANCEL:
        ok=backend->deferred(call.operation,input,output); break;
    case WEAVE_MPU_CALL_CAPABILITIES:
        for(unsigned i=0;i<4U;++i) output[i]=(uint8_t)(available>>(8U*i));
        ok=true; break;
    default: ok=backend->deferred(call.operation,input,output); break;
    }
    if(ok && call.output_size) ok=backend->copy_to(backend->context,call.output,output,call.output_size);
done:
    wipe_bytes(input,sizeof(input)); wipe_bytes(output,sizeof(output));
    return ok;
}
