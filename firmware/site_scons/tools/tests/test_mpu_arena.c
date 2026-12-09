#include "weave_mpu_arena.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t heap[32768];
static size_t allocated;
static unsigned offset, allocations, frees;
static bool oom;
void* pvPortTryMalloc(size_t size,size_t reserve) {
    assert(reserve==1024 && !allocated);
    if(oom || size>sizeof(heap)-offset) return NULL;
    allocated=size;++allocations;
    memset(heap+offset,0xa5,size);
    return heap+offset;
}
void vPortFree(void* ptr) {
    assert(ptr==heap+offset && allocated);
    for(size_t i=0;i<allocated;++i) assert(!heap[offset+i]);
    allocated=0;++frees;
}
int main(void) {
    const uint32_t needs[4]={3500,0,1500,900};
    for(offset=0;offset<4096;offset+=31) {
        WeaveMpuArena a={0};
        assert(weave_mpu_arena_alloc(&a,needs,1024));
        assert(a.range.size==4096+32+2048+1024);
        assert(a.allocation_size==a.range.size+4095);
        assert(weave_mpu_layout_valid(&a.layout,a.range));
        assert(a.range.base>=(uintptr_t)a.allocation &&
            (uint64_t)a.range.base+a.range.size<=(uintptr_t)a.allocation+a.allocation_size);
        for(size_t i=0;i<allocated;++i) assert(!heap[offset+i]);
        assert(!weave_mpu_arena_alloc(&a,needs,1024));
        memset(a.allocation,0x5c,a.allocation_size);
        weave_mpu_arena_free(&a);assert(!a.allocation && !a.range.size);
        weave_mpu_arena_free(&a);
    }
    assert(allocations==frees && !allocated);
    WeaveMpuArena a={0};
    oom=true;assert(!weave_mpu_arena_alloc(&a,needs,1024) && !a.allocation);oom=false;
    const uint32_t invalid[4]={0,0,1,32}, huge[4]={0x80000000,0x80000000,1,32};
    assert(!weave_mpu_arena_alloc(&a,invalid,1024));
    assert(!weave_mpu_arena_alloc(&a,huge,1024));
    assert(!weave_mpu_arena_alloc(&a,NULL,1024));
    assert(allocations==frees && !allocated);
    puts("MPU arena: allocation alignment, ownership, reserve, OOM and complete wipe PASS");
}
