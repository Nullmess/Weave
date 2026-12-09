#include "dfu_file.h"
#include "weave_boot_layout.h"

#include <furi_hal.h>
#include <toolbox/crc32_calc.h>

extern void* pvPortTryMalloc(size_t size, size_t reserve);

#define VALID_WHOLE_FILE_CRC 0xFFFFFFFF
#define DFU_SUFFIX_VERSION   0x011A
#define DFU_SIGNATURE        "DfuSe"

bool dfu_file_validate_crc(File* dfuf, const DfuPageTaskProgressCb progress_cb, void* context) {
    uint32_t file_crc = crc32_calc_file(dfuf, progress_cb, context);

    /* CRC DFU final inversé ; CRC32 fichier entier attendu FFFFFFFF */

    return file_crc == VALID_WHOLE_FILE_CRC;
}

uint8_t dfu_file_validate_headers(File* dfuf, const DfuValidationParams* reference_params) {
    furi_assert(reference_params);

    DfuPrefix dfu_prefix = {0};
    DfuSuffix dfu_suffix = {0};
    size_t bytes_read = 0;

    if(!storage_file_is_open(dfuf) || !storage_file_seek(dfuf, 0, true)) {
        return 0;
    }

    const uint64_t file_size = storage_file_size(dfuf);
    if(file_size < sizeof(DfuPrefix) + sizeof(TargetPrefix) + sizeof(ImageElementHeader) +
                       sizeof(DfuSuffix) + 1U || file_size > UINT32_MAX) return 0;
    const uint32_t dfu_suffix_offset = (uint32_t)file_size - sizeof(DfuSuffix);

    bytes_read = storage_file_read(dfuf, &dfu_prefix, sizeof(DfuPrefix));
    if(bytes_read != sizeof(DfuPrefix)) {
        return 0;
    }

    if(memcmp(dfu_prefix.szSignature, DFU_SIGNATURE, sizeof(dfu_prefix.szSignature)) != 0) {
        return 0;
    }

    if((dfu_prefix.bVersion != 1) || (dfu_prefix.DFUImageSize != dfu_suffix_offset)) {
        return 0;
    }

    if(!storage_file_seek(dfuf, dfu_suffix_offset, true)) {
        return 0;
    }

    bytes_read = storage_file_read(dfuf, &dfu_suffix, sizeof(DfuSuffix));
    if(bytes_read != sizeof(DfuSuffix)) {
        return 0;
    }

    if((dfu_suffix.bLength != sizeof(DfuSuffix)) || (dfu_suffix.bcdDFU != DFU_SUFFIX_VERSION)) {
        return 0;
    }
    if(dfu_suffix.ucDfuSignature_U != 'U' || dfu_suffix.ucDfuSignature_F != 'F' ||
       dfu_suffix.ucDfuSignature_D != 'D') return 0;

    if((dfu_suffix.idVendor != reference_params->vendor) ||
       (dfu_suffix.idProduct != reference_params->product) ||
       (dfu_suffix.bcdDevice != reference_params->device)) {
        return 0;
    }

    /* Only the CPU1 flash target (alternate setting zero) is supported by
     * the on-device updater. Our package generator emits one such target. */
    return dfu_prefix.bTargets == 1U ? 1U : 0U;
}

/* Validate the complete target before invoking any erase/program callback.
 * The address callback takes an inclusive address; check the entire last
 * flash page, including the erased padding after a partial final page. */
static bool dfu_walk(const DfuUpdateTask* task, File* file, uint32_t end, uint8_t* block
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
    , const WeaveBootTable* table, bool write
#endif
) {
    TargetPrefix target = {0};
    if(!storage_file_seek(file, sizeof(DfuPrefix), true) ||
       storage_file_read(file, &target, sizeof(target)) != sizeof(target)) return false;
    uint32_t pos = sizeof(DfuPrefix) + sizeof(target);
    if(end < pos || memcmp(target.szSignature, "Target", 6) ||
       target.bAlternateSetting != 0 || target.dwTargetSize != end - pos ||
       !target.dwNbElements || target.dwNbElements > (end - pos) / (sizeof(ImageElementHeader) + 1U))
        return false;

    const size_t page_size = furi_hal_flash_get_page_size();
    if(!page_size || page_size > UINT16_MAX || (page_size & (page_size - 1U))) return false;
    uint32_t next_address = 0;
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
    /* The authorized image is a single contiguous CPU1 element at flash base. */
    if(table && (page_size != WEAVE_BOOT_PAGE_SIZE || target.dwNbElements != 1U)) return false;
#endif
    for(uint32_t i = 0; i < target.dwNbElements; ++i) {
        ImageElementHeader element = {0};
        if(end - pos < sizeof(element) ||
           storage_file_read(file, &element, sizeof(element)) != sizeof(element)) return false;
        pos += sizeof(element);
        const uint32_t address = element.dwElementAddress;
        const uint32_t length = element.dwElementSize;
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
        if(table && (address !=
#ifdef WEAVE_BOOT_FIRST_STAGE
            WEAVE_BOOT_APP_BASE
#else
            furi_hal_flash_get_base()
#endif
            || length != weave_boot_image_size(table))) return false;
#endif
        if(!length || length > end - pos || (address & (page_size - 1U)) ||
           address < next_address || length > UINT32_MAX - address) return false;
        const uint32_t last = address + length - 1U;
        const uint32_t page_last = last | (uint32_t)(page_size - 1U);
        if(page_last == UINT32_MAX || !task->address_cb(address) || !task->address_cb(page_last))
            return false;
        const int16_t first_page = furi_hal_flash_get_page_number(address);
        const int16_t final_page = furi_hal_flash_get_page_number(page_last);
        if(first_page < 0 || final_page < first_page || final_page > UINT8_MAX) return false;
        next_address = page_last + 1U;

        if(block) {
            task->progress_cb(0, task->context);
            for(uint32_t offset = 0; offset < length;) {
                const size_t count = length - offset < page_size ? length - offset : page_size;
                if(storage_file_read(file, block, count) != count) return false;
                const int16_t page = furi_hal_flash_get_page_number(address + offset);
                if(page < 0 || page > UINT8_MAX) return false;
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
                if(table && !weave_boot_page_matches(table, (unsigned)(offset / page_size), block, count)) return false;
                if(write && !task->task_cb((uint8_t)page, block, (uint16_t)count)) return false;
#else
                if(!task->task_cb((uint8_t)page, block, (uint16_t)count)) return false;
#endif
                offset += count;
                task->progress_cb((uint8_t)((uint64_t)offset * 100U / length), task->context);
            }
        } else if(!storage_file_seek(file, pos + length, true)) {
            return false;
        }
        pos += length;
        if(storage_file_tell(file) != pos) return false;
    }
    return pos == end;
}

static bool dfu_process(const DfuUpdateTask* task, File* dfuf, const uint8_t n_targets
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
    , const WeaveBootTable* table
#endif
) {
    if(!task || !task->task_cb || !task->progress_cb || !task->address_cb ||
       n_targets != 1U || !storage_file_is_open(dfuf)) return false;
    const uint64_t size = storage_file_size(dfuf);
    if(size < sizeof(DfuPrefix) + sizeof(TargetPrefix) + sizeof(ImageElementHeader) +
                  sizeof(DfuSuffix) + 1U || size > UINT32_MAX) return false;
    const uint32_t end = (uint32_t)size - sizeof(DfuSuffix);
    if(!dfu_walk(task, dfuf, end, NULL
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
        , table, false
#endif
    )) return false;
    uint8_t* block = pvPortTryMalloc(furi_hal_flash_get_page_size(), 1024U);
    if(!block) return false;
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
    /* Authenticate the entire image before the first erase. Authenticate the
     * same RAM bytes again immediately before each flash callback. */
    const bool ok = table && dfu_walk(task, dfuf, end, block, table, false) &&
        dfu_walk(task, dfuf, end, block, table, true);
#else
    const bool ok = dfu_walk(task, dfuf, end, block);
#endif
    free(block);
    return ok;
}

bool dfu_file_process_targets(const DfuUpdateTask* task, File* file, uint8_t targets) {
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
    /* No alternate unsigned DFU entry in this profile. */
    (void)task; (void)file; (void)targets;
    return false;
#else
    return dfu_process(task, file, targets);
#endif
}
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
bool dfu_file_process_authenticated(const DfuUpdateTask* task, File* file, uint8_t targets, const WeaveBootTable* table) {
    return weave_boot_table_authorized(table) && dfu_process(task, file, targets, table);
}
#endif
