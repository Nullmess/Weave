#include "weave_boot_first_stage.h"

static uint32_t read_word(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) |
           ((uint32_t)p[2] << 16U) | ((uint32_t)p[3] << 24U);
}

static bool vectors_valid(const uint8_t* image, size_t size, uint32_t base) {
    const size_t vectors_size = WEAVE_BOOT_VECTOR_WORDS * sizeof(uint32_t);
    if(!image || size < vectors_size + 2U || size > UINT32_MAX - base ||
       read_word(image) != WEAVE_BOOT_RAM_TOP) return false;
    for(size_t i = 1; i < WEAVE_BOOT_VECTOR_WORDS; ++i) {
        const uint32_t vector = read_word(image + i * 4U);
        if(!vector && i != 1U) continue;
        const uint32_t address = vector & ~1U;
        if(!(vector & 1U) || address < base + vectors_size ||
           address - base > size - 2U) return false;
    }
    return true;
}

bool weave_boot_installed_matches(const WeaveBootTable* table, const uint8_t* image,
                                  size_t available) {
    const size_t size = weave_boot_image_size(table);
    if(!size || size > available || size > WEAVE_BOOT_FLASH_END - WEAVE_BOOT_APP_BASE ||
       !vectors_valid(image, size, WEAVE_BOOT_APP_BASE)) return false;
    for(size_t offset = 0; offset < size; offset += WEAVE_BOOT_PAGE_SIZE) {
        const size_t remaining = size - offset;
        const size_t count = remaining < WEAVE_BOOT_PAGE_SIZE ? remaining : WEAVE_BOOT_PAGE_SIZE;
        if(!weave_boot_page_matches(table, (unsigned)(offset / WEAVE_BOOT_PAGE_SIZE),
                                    image + offset, count)) return false;
    }
    return true;
}

bool weave_boot_recovery_matches(const WeaveBootTable* table, const uint8_t* image,
                                 size_t length) {
    return length <= WEAVE_BOOT_RECOVERY_MAX &&
           vectors_valid(image, length, WEAVE_BOOT_RAM_BASE) &&
           weave_boot_stage_matches(table, image, length);
}

bool weave_boot_encode_table_page(const WeaveBootTable* table, size_t offset, uint8_t* page) {
    if(!page || !weave_boot_table_valid(table) ||
       offset >= WEAVE_BOOT_TABLE_SLOT_SIZE || offset % WEAVE_BOOT_PAGE_SIZE ||
       sizeof(uint32_t) + table->size > WEAVE_BOOT_TABLE_SLOT_SIZE) return false;
    const size_t count = sizeof(uint32_t) + table->size;
    for(size_t i = 0; i < WEAVE_BOOT_PAGE_SIZE; ++i) {
        const size_t pos = offset + i;
        page[i] = pos >= count ? 0xffU : pos < sizeof(uint32_t) ?
            (uint8_t)(table->size >> (8U * pos)) : table->bytes[pos - sizeof(uint32_t)];
    }
    return true;
}
