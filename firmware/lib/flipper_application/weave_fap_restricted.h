#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Explicit restricted FAP ABI v1. No native SDK imports, constructors, FPU,
 * plugins, relocations or privileged callbacks. Code must be Thumb PIC. */
#define WEAVE_FAP_ISO_MAGIC UINT32_C(0x31495657) /* WVI1 */
#define WEAVE_FAP_ISO_MAGIC_V2 UINT32_C(0x32495657) /* WVI2: signed capability word after header */
#include "../../applications/services/weave/weave_hardware_policy.h"
#define WEAVE_FAP_ISO_MAX_CODE 16384U
#define WEAVE_FAP_ISO_MAX_RO 4096U
#define WEAVE_FAP_ISO_MAX_DATA 4096U
#define WEAVE_FAP_ISO_MAX_ARGS 256U
#define WEAVE_FAP_ISO_PENDING UINT32_C(0xffffffff)
#define WEAVE_FAP_ISO_DONE UINT32_C(0x57444f4e)
#define WEAVE_FAP_ISO_TIMEOUT_MS 5000U

typedef struct {
    uint32_t magic, code_size, ro_size, data_size, entry_offset;
} WeaveFapIsoHeader;
/* R0 on entry points to this structure in the task's private RW region.
 * data is zeroed scratch, args is NUL terminated, ro may be empty.
 * Store result before completion; then loop without returning. */
typedef struct {
    volatile uint32_t completion;
    volatile int32_t result;
    uint32_t ro, ro_size, data, data_size, args;
} WeaveFapIsoContext;
_Static_assert(sizeof(WeaveFapIsoHeader)==20U,"Restricted FAP header ABI");
_Static_assert(sizeof(WeaveFapIsoContext)==28U,"Restricted FAP context ABI");
bool weave_fap_iso_validate(const WeaveFapIsoHeader*, size_t section_size, uint32_t stack_size);

#ifdef WEAVE_RESTRICTED_FAP
#include "../../applications/services/weave/weave_mpu_arena.h"
#include "elf/elf_file.h"
typedef struct {
    WeaveMpuArena arena;
    WeaveFapIsoHeader header;
    uint32_t capabilities;
} WeaveFapIso;
bool weave_fap_iso_load(WeaveFapIso*, ELFFile*, uint32_t stack_size);
int32_t weave_fap_iso_run(WeaveFapIso*, const char* args);
void weave_fap_iso_free(WeaveFapIso*);
#endif
