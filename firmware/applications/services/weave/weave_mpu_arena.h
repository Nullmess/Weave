#pragma once
#include "weave_hardware_policy.h"

/* Descripteur alloc privilégié hors arena, à zéro, libéré après arrêt task et unmap */
typedef struct {
    void* allocation;
    size_t allocation_size;
    WeaveMpuRange range;
    WeaveMpuLayout layout;
} WeaveMpuArena;

/* Allocation unique, pas de métadonnées heap dans les régions exposées */
bool weave_mpu_arena_alloc(WeaveMpuArena* out, const uint32_t bytes[4], size_t reserve);
void weave_mpu_arena_free(WeaveMpuArena* arena);
