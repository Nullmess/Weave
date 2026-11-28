/**
 * @file elf_file.h
 * ELF file loader
 */
#pragma once
#include <storage/storage.h>
#include "../application_manifest.h"
#include "elf_api_interface.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ELFFile ELFFile;

typedef struct {
    const char* name;
    uint32_t address;
} ELFMemoryMapEntry;

typedef struct {
    uint32_t debug_link_size;
    uint8_t* debug_link;
} ELFDebugLinkInfo;

typedef struct {
    uint32_t mmap_entry_count;
    ELFMemoryMapEntry* mmap_entries;
    ELFDebugLinkInfo debug_link_info;
    off_t entry;
} ELFDebugInfo;

typedef enum {
    ELFFileLoadStatusSuccess = 0,
    ELFFileLoadStatusUnspecifiedError,
    ELFFileLoadStatusMissingImports,
} ELFFileLoadStatus;

typedef enum {
    ElfProcessSectionResultNotFound,
    ElfProcessSectionResultCannotProcess,
    ElfProcessSectionResultSuccess,
} ElfProcessSectionResult;

typedef enum {
    ElfLoadSectionTableResultError,
    ElfLoadSectionTableResultNoMemory,
    ElfLoadSectionTableResultSuccess,
} ElfLoadSectionTableResult;

typedef bool(ElfProcessSection)(File* file, size_t offset, size_t size, void* context);

ELFFile* elf_file_alloc(Storage* storage, const ElfApiInterface* api_interface);

void elf_file_free(ELFFile* elf_file);

bool elf_file_open(ELFFile* elf_file, const char* path);
bool elf_file_open_verified(ELFFile* elf_file, const char* path, const uint8_t* expected);
/* Return true only for a well-formed table with no section of this name. */
bool elf_file_section_absent(ELFFile*, const char*);
/* Read a bounded slice of a uniquely named section using authenticated block reads. */
bool elf_file_read_verified_slice(ELFFile*, const char*, size_t offset, void*, size_t size, size_t* total);
bool elf_file_read_section(ELFFile* elf_file, const char* name, void* output, size_t size);

/* Chargement table sections ELF : étape 1 */

ElfLoadSectionTableResult elf_file_load_section_table(ELFFile* elf_file);

/* Load stage 2 : charger sections et relocations */

ELFFileLoadStatus elf_file_load_sections(ELFFile* elf_file);

/* Stage 3 pre-run obligatoire avant tout code ELF, dont constructeurs statiques */

void elf_file_call_init(ELFFile* elf);

bool elf_file_is_init_complete(ELFFile* elf);

void* elf_file_get_entry_point(ELFFile* elf_file);

/* Stage 5 post-run obligatoire si code ELF exécuté, dont destructeurs statiques */

void elf_file_call_fini(ELFFile* elf);

const ElfApiInterface* elf_file_get_api_interface(ELFFile* elf_file);

void elf_file_init_debug_info(ELFFile* elf_file, ELFDebugInfo* debug_info);

void elf_file_clear_debug_info(ELFDebugInfo* debug_info);

ElfProcessSectionResult elf_process_section(
    ELFFile* elf_file,
    const char* name,
    ElfProcessSection* process_section,
    void* context);

#ifdef __cplusplus
}
#endif
