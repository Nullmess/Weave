#include <furi.h>
#include <furi_hal.h>
#include <flipper.h>
#include <alt_boot.h>

#include <fatfs.h>
#include <flipper_format/flipper_format.h>

#include <update_util/update_manifest.h>
#include <update_util/update_path_policy.h>
#include <update_util/update_operation.h>
#include <toolbox/path.h>
#include <toolbox/crc32_calc.h>
#include <stm32wb55_linker.h>
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
#include <update_util/weave_boot_policy.h>
#include <update_util/weave_boot_layout.h>
#ifdef WEAVE_BOOT_FIRST_STAGE
#include <update_util/weave_boot_first_stage.h>
#endif
#endif

extern void* pvPortTryMalloc(size_t size, size_t reserve);
#define UPDATE_MANIFEST_MAX_BYTES (16U * 1024U)
#define UPDATE_HEAP_RESERVE 1024U

#define UPDATE_POINTER_FILE_PATH "/" UPDATE_MANIFEST_POINTER_FILE_NAME

static FATFS* pfs = NULL;

static bool flipper_update_mount_sd(void) {
    for(int i = 0; i < furi_hal_sd_max_mount_retry_count(); ++i) {
        if(furi_hal_sd_init((i % 2) == 0) != FuriStatusOk) {
            /* Prochaine tentative sans reset carte : attendre stabilisation */
            furi_delay_ms(1000);
            continue;
        }

        if(f_mount(pfs, "/", 1) == FR_OK) {
            return true;
        }
    }
    return false;
}

static bool flipper_update_init(void) {
    /* TODO FL-3504: configurer périphériques manquants */
    furi_hal_bus_enable(FuriHalBusHSEM);
    furi_hal_bus_enable(FuriHalBusIPCC);
    furi_hal_bus_enable(FuriHalBusRNG);
    furi_hal_bus_enable(FuriHalBusUSART1);

    furi_hal_clock_init();
    furi_hal_rtc_init();
    furi_hal_interrupt_init();

    furi_hal_spi_config_init();

    fatfs_init();
    if(!furi_hal_sd_is_present()) {
        return false;
    }

    pfs = pvPortTryMalloc(sizeof(FATFS), UPDATE_HEAP_RESERVE);
    if(!pfs) return false;
    if(flipper_update_mount_sd()) return true;
    f_mount(NULL, "/", 0);
    free(pfs);
    pfs = NULL;
    return false;
}

/* A CRC is only an accidental-corruption check, not an authentication check.
 * Read exactly the opened file's bounded size, never a whole 64KiB chunk
 * into an allocation sized for a smaller file. Reject short reads and errors. */
static bool boot_read_exact(FIL* file, uint8_t* out, size_t size) {
    while(size) {
        const UINT wanted = size > 4096U ? 4096U : (UINT)size;
        UINT got = 0;
        if(f_read(file, out, wanted, &got) != FR_OK || got != wanted) return false;
        out += got;
        size -= got;
    }
    return true;
}

/* The RAM updater is linked at SRAM1_BASE and uses the firmware's stack top.
 * A bad vector or an image overlapping the active stack must never be jumped to. */
static bool boot_stage_layout_valid(const uint8_t* img, size_t size,
                                    uint32_t base, uint32_t stack_top, uint32_t stack_size) {
    if(!img || size < 10U || stack_top <= base || stack_size >= stack_top - base ||
       size > stack_top - base - stack_size) return false;
    uint32_t sp, reset;
    memcpy(&sp, img, sizeof(sp));
    memcpy(&reset, img + sizeof(sp), sizeof(reset));
    const uint32_t entry = reset & ~UINT32_C(1);
    return sp == stack_top && !(sp & 7U) && (reset & 1U) &&
           entry >= base && entry - base >= 8U && entry - base <= size - 2U;
}

static bool flipper_update_load_stage(const FuriString* work_dir, UpdateManifest* manifest) {
    FIL file;
    FuriString* loader_img_path = furi_string_alloc_set(work_dir);
    path_append(loader_img_path, furi_string_get_cstr(manifest->staged_loader_file));
    const FRESULT opened = f_open(&file, furi_string_get_cstr(loader_img_path), FA_OPEN_EXISTING | FA_READ);
    furi_string_free(loader_img_path);
    if(opened != FR_OK) return false;

#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
    uint8_t stage_digest[32];
    if(!weave_boot_table_valid(manifest->boot_table)) {
        f_close(&file);
        return false;
    }
    memcpy(stage_digest, manifest->boot_table->bytes + 8U, sizeof(stage_digest));
    free(manifest->boot_table);
    manifest->boot_table = NULL;
#endif
    const uint32_t base = SRAM1_BASE;
    const uint32_t top = (uint32_t)(uintptr_t)&_stack_end;
    const uint32_t stack_size = (uint32_t)(uintptr_t)&_stack_size;
    const FSIZE_t length = f_size(&file);
    uint8_t* img = NULL;
    bool valid = false;
    if(top > base && stack_size < top - base && length >= 10U &&
       length <= top - base - stack_size
#ifdef WEAVE_BOOT_FIRST_STAGE
       && length <= WEAVE_BOOT_RECOVERY_MAX
#endif
    ) {
        img = pvPortTryMalloc((size_t)length, UPDATE_HEAP_RESERVE);
        if(img) {
            valid = boot_read_exact(&file, img, (size_t)length) &&
                    boot_stage_layout_valid(img, (size_t)length, base, top, stack_size) &&
                    crc32_calc_buffer(0, img, (size_t)length) == manifest->staged_loader_crc;
        }
    }
    if(f_close(&file) != FR_OK) valid = false;
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
    /* Hash the exact RAM buffer that will execute, not a second SD read. */
    /* The stock boot stack is only 1 KiB. Refuse until an approved linker
     * profile reserves more stack and its peak usage has been measured. */
    if(valid) valid = stack_size >= 8192U && weave_boot_digest_matches(stage_digest, img, (size_t)length);
#endif
    if(valid) {
        /* The destination reuses the running firmware's data area. No further
         * filesystem/heap access is safe after this copy. */
        __disable_irq();
        memmove((void*)(uintptr_t)base, img, (size_t)length);
        LL_SYSCFG_SetRemapMemory(LL_SYSCFG_REMAP_SRAM);
        furi_hal_switch(0x0);
        return true;
    }
    free(img);
    return false;
}

static bool flipper_update_get_manifest_path(FuriString* out_path) {
    FIL file;
    char manifest_name_buf[UPDATE_OPERATION_MAX_MANIFEST_PATH_LEN] = {0};
    furi_string_reset(out_path);
    if(f_open(&file, UPDATE_POINTER_FILE_PATH, FA_OPEN_EXISTING | FA_READ) != FR_OK) return false;
    const FSIZE_t length = f_size(&file);
    const size_t prefix = strlen(STORAGE_EXT_PATH_PREFIX);
    bool valid = length > prefix + 1U && length < sizeof(manifest_name_buf) &&
                 boot_read_exact(&file, (uint8_t*)manifest_name_buf, (size_t)length) &&
                 !memchr(manifest_name_buf, 0, (size_t)length) &&
                 !strncmp(manifest_name_buf, STORAGE_EXT_PATH_PREFIX "/", prefix + 1U) &&
                 update_path_absolute_valid(manifest_name_buf + prefix);
    if(f_close(&file) != FR_OK) valid = false;
    if(valid) furi_string_set(out_path, manifest_name_buf + prefix);
    return valid;
}

#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
static WeaveBootTable* boot_read_table(const FuriString* manifest_path) {
    FuriString* path = furi_string_alloc();
    path_extract_dirname(furi_string_get_cstr(manifest_path), path);
    path_append(path, WEAVE_BOOT_TABLE_NAME);
    FIL file;
    const FRESULT opened = f_open(&file, furi_string_get_cstr(path), FA_OPEN_EXISTING | FA_READ);
    furi_string_free(path);
    if(opened != FR_OK) return NULL;
    const FSIZE_t length = f_size(&file);
    WeaveBootTable* table = NULL;
    bool ok = false;
    if(length >= WEAVE_BOOT_HEADER_SIZE && length <= WEAVE_BOOT_MAX_TABLE) {
        table = pvPortTryMalloc(sizeof(*table), UPDATE_HEAP_RESERVE);
        if(table) {
            table->size = (size_t)length;
            ok = boot_read_exact(&file, table->bytes, table->size);
        }
    }
    if(f_close(&file) != FR_OK) ok = false;
    if(ok && weave_boot_table_authorized(table)) return table;
    free(table);
    return NULL;
}
#endif

static UpdateManifest* flipper_update_process_manifest(const FuriString* manifest_path) {
    FIL file;
    if(f_open(&file, furi_string_get_cstr(manifest_path), FA_OPEN_EXISTING | FA_READ) != FR_OK) return NULL;
    const FSIZE_t length = f_size(&file);
    uint8_t* data = NULL;
    bool valid = false;
    if(length && length <= UPDATE_MANIFEST_MAX_BYTES) {
        data = pvPortTryMalloc((size_t)length, UPDATE_HEAP_RESERVE);
        if(data) valid = boot_read_exact(&file, data, (size_t)length);
    }
    if(f_close(&file) != FR_OK) valid = false;
    UpdateManifest* manifest = NULL;
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
    WeaveBootTable* table = valid ? boot_read_table(manifest_path) : NULL;
    valid = table && weave_boot_manifest_matches(table, data, (size_t)length);
#endif
    if(valid) {
        manifest = update_manifest_alloc();
        if(!update_manifest_init_mem(manifest, data, (uint16_t)length)
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
           || !update_manifest_boot_allowed(manifest)
#endif
        ) {
            update_manifest_free(manifest);
            manifest = NULL;
        }
    }
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
    if(manifest) manifest->boot_table = table;
    else free(table);
#endif
    free(data);
    return manifest;
}

void flipper_boot_update_exec(void) {
    if(!flipper_update_init()) {
        return;
    }

    FuriString* work_dir = furi_string_alloc();
    FuriString* manifest_path = furi_string_alloc();

    do {
        if(!flipper_update_get_manifest_path(manifest_path)) {
            break;
        }

        UpdateManifest* manifest = flipper_update_process_manifest(manifest_path);
        if(!manifest) {
            break;
        }

        /* Repeat the checks at boot: SD files may have changed since prepare. */
        const uint8_t target = furi_hal_version_get_hw_target();
        if(manifest->manifest_version < UPDATE_OPERATION_MIN_MANIFEST_VERSION ||
           (target && target != manifest->target)) {
            update_manifest_free(manifest);
            break;
        }
        path_extract_dirname(furi_string_get_cstr(manifest_path), work_dir);
        if(!flipper_update_load_stage(work_dir, manifest)) {
            update_manifest_free(manifest);
        }
    } while(false);
    furi_string_free(manifest_path);
    furi_string_free(work_dir);
    f_mount(NULL, "/", 0);
    free(pfs);
    pfs = NULL;
}
