#pragma once
#include "weave_hardware_policy.h"

/* Privileged loader-owned allocation descriptor. Keep outside the arena.
 * Initialize to zero and serialize access; release only after the task is
 * stopped, all MPU mappings are removed and DMA references are drained. */
typedef struct {
    void* allocation;
    size_t allocation_size;
    WeaveMpuRange range;
    WeaveMpuLayout layout;
} WeaveMpuArena;

/* Single allocation; no heap metadata lies inside the exposed regions. */
bool weave_mpu_arena_alloc(WeaveMpuArena* out, const uint32_t bytes[4], size_t reserve);
void weave_mpu_arena_free(WeaveMpuArena* arena);
