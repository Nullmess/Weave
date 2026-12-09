#include "weave_mpu_arena.h"
#include "weave_mpu_context.h"

extern void* pvPortTryMalloc(size_t size, size_t reserve);
extern void vPortFree(void* ptr);

static void wipe(void* ptr, size_t size) {
    volatile uint8_t* p = ptr;
    while(size--) *p++ = 0;
}

bool weave_mpu_arena_alloc(WeaveMpuArena* out, const uint32_t bytes[4], size_t reserve) {
    if(!out || out->allocation || !bytes) return false;
    /* Sorted placement at a base aligned to the largest region has no gaps. */
    uint64_t total = 0;
    uint32_t alignment = 32;
    for(unsigned i=0;i<4;++i) {
        if(bytes[i] > UINT32_C(0x80000000) || (!bytes[i] && (i==0 || i==3))) return false;
        uint32_t rounded = 32;
        while(rounded < bytes[i]) rounded <<= 1;
        total += rounded;
        if(rounded > alignment) alignment = rounded;
    }
    const uint64_t required = total + alignment - 1U;
    if(total > UINT32_MAX || required > UINT32_MAX || required > SIZE_MAX) return false;
    void* raw = pvPortTryMalloc((size_t)required, reserve);
    if(!raw) return false;
    const uintptr_t start = (uintptr_t)raw;
    if(start > UINT32_MAX || (uint64_t)start + required > (UINT64_C(1)<<32)) {
        vPortFree(raw);
        return false;
    }
    const uint64_t base = ((uint64_t)start + alignment - 1U) & ~((uint64_t)alignment - 1U);
    WeaveMpuArena a = {.allocation=raw,.allocation_size=(size_t)required,
        .range={(uint32_t)base,(uint32_t)total}};
    if(!weave_mpu_plan_layout(a.range, bytes, &a.layout)) {
        wipe(raw,(size_t)required);
        vPortFree(raw);
        return false;
    }
    wipe(raw,(size_t)required);
    *out=a;
    return true;
}

void weave_mpu_arena_free(WeaveMpuArena* arena) {
    if(!arena || !arena->allocation) return;
    wipe(arena->allocation,arena->allocation_size);
    vPortFree(arena->allocation);
    *arena=(WeaveMpuArena){0};
}
