#include "weave_mpu_context.h"

static uint64_t range_end(WeaveMpuRange r) { return (uint64_t)r.base + r.size; }
static bool fits(WeaveMpuRange r, uint32_t address, uint32_t size) {
    return size && address >= r.base && (uint64_t)address + size <= range_end(r);
}

bool weave_mpu_plan_layout(WeaveMpuRange arena, const uint32_t bytes[4], WeaveMpuLayout* out) {
    if(!out) return false;
    *out = (WeaveMpuLayout){0};
    if(!bytes || !arena.size || range_end(arena) > (UINT64_C(1) << 32)) return false;
    WeaveMpuRange r[4] = {0};
    unsigned order[4] = {0, 1, 2, 3};
    for(unsigned i = 0; i < 4; ++i) {
        if(bytes[i] > UINT32_C(0x80000000) || (!bytes[i] && (i == 0 || i == 3))) return false;
        uint32_t size = 32U;
        while(size < bytes[i]) size <<= 1;
        r[i].size = size;
    }
    /* Largest-first placement limits alignment waste for power-of-two regions. */
    for(unsigned i = 1; i < 4; ++i) {
        unsigned j = i, item = order[i];
        while(j && r[order[j-1]].size < r[item].size) {
            order[j] = order[j-1]; --j;
        }
        order[j] = item;
    }
    uint64_t cursor = arena.base;
    for(unsigned i = 0; i < 4; ++i) {
        WeaveMpuRange* slot = &r[order[i]];
        cursor = (cursor + slot->size - 1U) & ~((uint64_t)slot->size - 1U);
        if(cursor + slot->size > range_end(arena)) return false;
        slot->base = (uint32_t)cursor;
        cursor += slot->size;
    }
    WeaveMpuLayout planned = {r[0], r[1], r[2], r[3]};
    if(!weave_mpu_layout_valid(&planned, arena)) return false;
    *out = planned;
    return true;
}

typedef struct {
    const WeaveMpuCallBackend* original;
    uint32_t frame, frame_size;
} GuardedBackend;
static bool guarded_read(void* ctx, uint32_t address, void* out, size_t size) {
    const GuardedBackend* g = ctx;
    return g->original->copy_from(g->original->context, address, out, size);
}
static bool guarded_write(void* ctx, uint32_t address, const void* in, size_t size) {
    const GuardedBackend* g = ctx;
    if((uint64_t)address < (uint64_t)g->frame + g->frame_size &&
       (uint64_t)g->frame < (uint64_t)address + size) return false;
    return g->original->copy_to(g->original->context, address, in, size);
}

typedef struct {
    uint32_t address, size, request;
} CheckedFrame;

static bool check_frame(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    const WeaveMpuSvcContext* context, const WeaveMpuCallBackend* backend, CheckedFrame* out) {
    if(!context || !backend || !backend->copy_from || !backend->copy_to ||
       !weave_mpu_layout_valid(layout, arena)) return false;
    /* EXC_RETURN is captured from the handler LR. The core registers start at
     * PSP in both frame types; extended frames reserve another 18 words. */
    const bool extended = context->exc_return == WEAVE_MPU_EXC_RETURN_THREAD_PSP_FPU;
    if((!extended && context->exc_return != WEAVE_MPU_EXC_RETURN_THREAD_PSP) ||
       !(context->control & 1U) || (context->control & ~UINT32_C(7)) ||
       (!extended && (context->control & 4U))) return false;
    const uint32_t address = context->frame_address;
    uint32_t frame[8];
    const uint32_t minimum = extended ? 26U * sizeof(uint32_t) : sizeof(frame);
    if((address & 7U) || (uint64_t)address < (uint64_t)layout->stack.base + WEAVE_MPU_STACK_GUARD_SIZE ||
       !fits(layout->stack, address, minimum) ||
       !backend->copy_from(backend->context, address, frame, sizeof(frame))) return false;
    const uint32_t pc = frame[6], xpsr = frame[7];
    const uint32_t frame_size = minimum + ((xpsr & (1U << 9)) ? 4U : 0U);
    /* Thumb thread state, valid instruction and resume PC, full alignment pad. */
    if(!(xpsr & (1U << 24)) || (xpsr & 0x1ffU) || (pc & 1U) || pc < 2U ||
       !fits(layout->stack, address, frame_size) || !fits(layout->code, pc-2U, 4U)) return false;
    uint8_t instruction[2];
    if(!backend->copy_from(backend->context, pc-2U, instruction, sizeof(instruction)) ||
       instruction[0] != WEAVE_MPU_SVC_NUMBER || instruction[1] != 0xdfU) return false;
    *out = (CheckedFrame){address, frame_size, frame[0]};
    return true;
}

static bool dispatch_checked(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    const CheckedFrame* frame, const WeaveMpuCallBackend* backend) {
    GuardedBackend guarded = {backend, frame->address, frame->size};
    const WeaveMpuCallBackend safe = {&guarded, guarded_read, guarded_write, backend->sha256,
        backend->capabilities, backend->hmac, backend->hkdf, backend->deferred};
    return weave_mpu_dispatch_call(layout, arena, frame->request, &safe);
}

bool weave_mpu_svc_dispatch(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    const WeaveMpuSvcContext* context, const WeaveMpuCallBackend* backend) {
    CheckedFrame frame;
    return check_frame(layout, arena, context, backend, &frame) &&
        dispatch_checked(layout, arena, &frame, backend);
}

WeaveMpuSvcResult weave_mpu_svc_complete(const WeaveMpuLayout* layout, WeaveMpuRange arena,
    const WeaveMpuSvcContext* context, const WeaveMpuCallBackend* backend) {
    CheckedFrame frame;
    if(!check_frame(layout, arena, context, backend, &frame)) return WeaveMpuSvcInvalidFrame;
    const uint32_t result = dispatch_checked(layout, arena, &frame, backend) ? 1U : 0U;
    /* The only frame write is this fixed-width return value, never a user
     * selected address. The trusted handler keeps the task and frame pinned. */
    if(!backend->copy_to(backend->context, frame.address, &result, sizeof(result)))
        return WeaveMpuSvcInvalidFrame;
    return result ? WeaveMpuSvcCompleted : WeaveMpuSvcRejected;
}
