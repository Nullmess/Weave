#include "update_task.h"
#include "update_task_i.h"

#include <furi.h>
#include <furi_hal.h>
#include <storage/storage.h>
#include <toolbox/path.h>
#include <update_util/dfu_file.h>
#include <update_util/weave_boot_layout.h>
#ifdef WEAVE_BOOT_FIRST_STAGE
#include <update_util/weave_boot_first_stage.h>
#endif
#include <update_util/update_operation.h>
#include <toolbox/tar/tar_archive.h>
#include <toolbox/crc32_calc.h>

extern void* pvPortTryMalloc(size_t size, size_t reserve);

#define TAG "UpdWorkerRam"

#define STM_DFU_VENDOR_ID            0x0483
#define STM_DFU_PRODUCT_ID           0xDF11
/* Inséré dans DFU par build pipeline */
#define FLIPPER_ZERO_DFU_DEVICE_CODE 0xFFFF
/* Délai restart système CPU2 avant crash, en ms */
#define C2_MODE_SWITCH_TIMEOUT       10000

static const DfuValidationParams flipper_dfu_params = {
    .device = FLIPPER_ZERO_DFU_DEVICE_CODE,
    .product = STM_DFU_PRODUCT_ID,
    .vendor = STM_DFU_VENDOR_ID,
};

static void update_task_file_progress(const uint8_t progress, void* context) {
    UpdateTask* update_task = context;
    update_task_set_progress(update_task, UpdateTaskStageProgress, progress);
}

static bool page_task_compare_flash(
    const uint8_t i_page,
    const uint8_t* update_block,
    uint16_t update_block_len) {
    const size_t page_addr = furi_hal_flash_get_base() + furi_hal_flash_get_page_size() * i_page;
    return memcmp(update_block, (void*)page_addr, update_block_len) == 0;
}

/* Adresse flash limitée à mémoire inscriptible */

static bool check_address_boundaries(const size_t address) {
    const size_t min_allowed_address =
#ifdef WEAVE_BOOT_FIRST_STAGE
        WEAVE_BOOT_APP_BASE;
#else
        furi_hal_flash_get_base();
#endif
    const size_t max_allowed_address = (size_t)furi_hal_flash_get_free_end_address();
    return (address >= min_allowed_address) && (address < max_allowed_address);
}

static bool update_task_flash_program_page(
    const uint8_t i_page,
    const uint8_t* update_block,
    uint16_t update_block_len) {
    furi_hal_flash_program_page(i_page, update_block, update_block_len);
    return true;
}

#ifdef WEAVE_BOOT_FIRST_STAGE
/* Commit the table only after a complete authenticated write/readback of the
 * installed image. A torn table or image fails closed at the next reset;
 * the independent first stage can reload the same authorized RAM updater. */
static bool commit_installed_table(const WeaveBootTable* table) {
    const uintptr_t end = (uintptr_t)furi_hal_flash_get_free_end_address();
    if(end <= WEAVE_BOOT_APP_BASE || !weave_boot_table_authorized(table) ||
       !weave_boot_installed_matches(table, (const uint8_t*)WEAVE_BOOT_APP_BASE,
                                     end - WEAVE_BOOT_APP_BASE)) return false;
    uint8_t* block = pvPortTryMalloc(WEAVE_BOOT_PAGE_SIZE, 1024U);
    if(!block) return false;
    bool ok = true;
    for(size_t offset = 0; offset < WEAVE_BOOT_TABLE_SLOT_SIZE; offset += WEAVE_BOOT_PAGE_SIZE) {
        if(!weave_boot_encode_table_page(table, offset, block)) { ok = false; break; }
        const uintptr_t address = WEAVE_BOOT_TABLE_BASE + offset;
        const int16_t page = furi_hal_flash_get_page_number(address);
        if(page < 0 || page > UINT8_MAX) { ok = false; break; }
        furi_hal_flash_program_page((uint8_t)page, block, WEAVE_BOOT_PAGE_SIZE);
        if(memcmp(block, (const void*)address, WEAVE_BOOT_PAGE_SIZE)) { ok = false; break; }
    }
    free(block);
    return ok;
}
#endif

static bool update_task_write_dfu(UpdateTask* update_task) {
    DfuUpdateTask page_task = {
        .address_cb = &check_address_boundaries,
        .progress_cb = &update_task_file_progress,
        .task_cb = &update_task_flash_program_page,
        .context = update_task,
    };

    bool success = false;
    do {
        update_task_set_progress(update_task, UpdateTaskStageValidateDFUImage, 0);
        CHECK_RESULT(
            update_task_open_file(update_task, update_task->manifest->firmware_dfu_image));
        CHECK_RESULT(
            dfu_file_validate_crc(update_task->file, &update_task_file_progress, update_task));

        const uint8_t valid_targets =
            dfu_file_validate_headers(update_task->file, &flipper_dfu_params);
        if(valid_targets == 0) {
            break;
        }

        update_task_set_progress(update_task, UpdateTaskStageFlashWrite, 0);
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
        CHECK_RESULT(dfu_file_process_authenticated(&page_task, update_task->file, valid_targets,
            update_task->manifest->boot_table));
#else
        CHECK_RESULT(dfu_file_process_targets(&page_task, update_task->file, valid_targets));
#endif

        page_task.task_cb = &page_task_compare_flash;

        update_task_set_progress(update_task, UpdateTaskStageFlashValidate, 0);
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
        CHECK_RESULT(dfu_file_process_authenticated(&page_task, update_task->file, valid_targets,
            update_task->manifest->boot_table));
#else
        CHECK_RESULT(dfu_file_process_targets(&page_task, update_task->file, valid_targets));
#endif
#ifdef WEAVE_BOOT_FIRST_STAGE
        CHECK_RESULT(commit_installed_table(update_task->manifest->boot_table));
#endif
        success = true;
    } while(false);

    return success;
}

static bool update_task_write_stack_data(UpdateTask* update_task) {
    furi_check(storage_file_is_open(update_task->file));
    const size_t FLASH_PAGE_SIZE = furi_hal_flash_get_page_size();

    const uint64_t file_size = storage_file_size(update_task->file);
    const uint32_t address = update_task->manifest->radio_address;
    if(!FLASH_PAGE_SIZE || FLASH_PAGE_SIZE > UINT16_MAX ||
       (FLASH_PAGE_SIZE & (FLASH_PAGE_SIZE - 1U)) || (address & (FLASH_PAGE_SIZE - 1U)) ||
       !file_size || file_size > UINT32_MAX - address ||
       !storage_file_seek(update_task->file, 0, true)) return false;
    const uint32_t stack_size = (uint32_t)file_size;
    const uint32_t last = (address + stack_size - 1U) | (uint32_t)(FLASH_PAGE_SIZE - 1U);
    if(!check_address_boundaries(address) || !check_address_boundaries(last)) return false;
    const int16_t first_page = furi_hal_flash_get_page_number(address);
    const int16_t last_page = furi_hal_flash_get_page_number(last);
    if(first_page < 0 || last_page < first_page || last_page > UINT8_MAX) return false;

    update_task_set_progress(update_task, UpdateTaskStageRadioWrite, 0);
    uint8_t* fw_block = pvPortTryMalloc(FLASH_PAGE_SIZE, 1024U);
    if(!fw_block) return false;
    uint32_t element_offs = 0;
    while(element_offs < stack_size) {
        const size_t count = stack_size - element_offs < FLASH_PAGE_SIZE ?
                                 stack_size - element_offs : FLASH_PAGE_SIZE;
        if(storage_file_read(update_task->file, fw_block, count) != count) break;
        const int16_t i_page = furi_hal_flash_get_page_number(address + element_offs);
        if(i_page < 0 || i_page > UINT8_MAX) break;
        furi_hal_flash_program_page((uint8_t)i_page, fw_block, (uint16_t)count);
        element_offs += count;
        update_task_set_progress(
            update_task, UpdateTaskStageProgress, (uint8_t)((uint64_t)element_offs * 100U / stack_size));
    }

    free(fw_block);
    return element_offs == stack_size;
}

static void update_task_wait_for_restart(UpdateTask* update_task) {
    update_task_set_progress(update_task, UpdateTaskStageRadioBusy, 70);
    furi_delay_ms(C2_MODE_SWITCH_TIMEOUT);
    furi_crash("C2 timeout");
}

static bool update_task_write_stack(UpdateTask* update_task) {
    UpdateManifest* manifest = update_task->manifest;
    do {
        FURI_LOG_W(TAG, "Writing stack");
        update_task_set_progress(update_task, UpdateTaskStageRadioImageValidate, 0);
        CHECK_RESULT(update_task_open_file(update_task, manifest->radio_image));
        CHECK_RESULT(
            crc32_calc_file(update_task->file, &update_task_file_progress, update_task) ==
            manifest->radio_crc);

        CHECK_RESULT(update_task_write_stack_data(update_task));
        update_task_set_progress(update_task, UpdateTaskStageRadioInstall, 10);
        CHECK_RESULT(
            ble_glue_fus_stack_install(manifest->radio_address, 0) != BleGlueCommandResultError);
        update_task_set_progress(update_task, UpdateTaskStageProgress, 80);
        CHECK_RESULT(ble_glue_fus_wait_operation() == BleGlueCommandResultOK);
        update_task_set_progress(update_task, UpdateTaskStageProgress, 100);

        update_task_wait_for_restart(update_task);
    } while(false);
    return false; /* Retour uniquement en cas d’échec */
}

static bool update_task_remove_stack(UpdateTask* update_task) {
    do {
        FURI_LOG_W(TAG, "Removing stack");
        update_task_set_progress(update_task, UpdateTaskStageRadioErase, 30);
        CHECK_RESULT(ble_glue_fus_stack_delete() != BleGlueCommandResultError);
        update_task_set_progress(update_task, UpdateTaskStageProgress, 80);
        CHECK_RESULT(ble_glue_fus_wait_operation() == BleGlueCommandResultOK);
        update_task_set_progress(update_task, UpdateTaskStageProgress, 100);

        update_task_wait_for_restart(update_task);
    } while(false);
    return false; /* Retour uniquement en cas d’échec */
}

static bool update_task_manage_radiostack(UpdateTask* update_task) {
    update_task_set_progress(update_task, UpdateTaskStageRadioBusy, 10);
    bool success = false;
    do {
        CHECK_RESULT(ble_glue_wait_for_c2_start(FURI_HAL_BT_C2_START_TIMEOUT));

        const BleGlueC2Info* c2_state = ble_glue_get_c2_info();

        const UpdateManifestRadioVersion* radio_ver = &update_task->manifest->radio_version;
        bool stack_version_match = (c2_state->VersionMajor == radio_ver->version.major) &&
                                   (c2_state->VersionMinor == radio_ver->version.minor) &&
                                   (c2_state->VersionSub == radio_ver->version.sub) &&
                                   (c2_state->VersionBranch == radio_ver->version.branch) &&
                                   (c2_state->VersionReleaseType == radio_ver->version.release);
        bool stack_missing = (c2_state->VersionMajor == 0) && (c2_state->VersionMinor == 0);

        if(c2_state->mode == BleGlueC2ModeStack) {
            /* FUS actif : StackType indisponible */
            bool total_stack_match = stack_version_match &&
                                     (c2_state->StackType == radio_ver->version.type);
            if(total_stack_match) {

                FURI_LOG_W(TAG, "Stack version is up2date");
                furi_hal_rtc_reset_flag(FuriHalRtcFlagC2Update);
                success = true;
                break;
            } else {
                /* Version/type incompatible : boot FUS pour update */
                FURI_LOG_W(TAG, "Restarting to FUS");
                furi_hal_rtc_set_flag(FuriHalRtcFlagC2Update);
                update_task_set_progress(update_task, UpdateTaskStageProgress, 20);

                CHECK_RESULT(furi_hal_bt_ensure_c2_mode(BleGlueC2ModeFUS));

                update_task_wait_for_restart(update_task);
            }
        } else if(c2_state->mode == BleGlueC2ModeFUS) {

            FURI_LOG_W(TAG, "Waiting for FUS to settle");
            update_task_set_progress(update_task, UpdateTaskStageProgress, 30);
            CHECK_RESULT(ble_glue_fus_wait_operation() == BleGlueCommandResultOK);
            if(stack_version_match) {
                /* FUS : match version partiel sans StackType */
                if(furi_hal_rtc_is_flag_set(FuriHalRtcFlagC2Update)) {
                    /* Version stack incompatible : effacer flag et abandonner stack */

                    furi_hal_rtc_reset_flag(FuriHalRtcFlagC2Update);
                    FURI_LOG_W(TAG, "Forcing stack removal (match)");
                    CHECK_RESULT(update_task_remove_stack(update_task));
                } else {
                    /* Stack récemment installée : démarrer pour vérifier version */

                    FURI_LOG_W(TAG, "Starting stack to check full version");
                    update_task_set_progress(update_task, UpdateTaskStageProgress, 50);
                    CHECK_RESULT(furi_hal_bt_ensure_c2_mode(BleGlueC2ModeStack));

                    update_task_wait_for_restart(update_task);
                }
            } else {
                if(stack_missing) {
                    /* Install stack. */
                    CHECK_RESULT(update_task_write_stack(update_task));
                } else {
                    CHECK_RESULT(update_task_remove_stack(update_task));
                }
            }
        }
    } while(false);

    return success;
}

bool update_task_validate_optionbytes(UpdateTask* update_task) {
    update_task_set_progress(update_task, UpdateTaskStageOBValidation, 0);

    bool match = true;
    bool ob_dirty = false;
    const UpdateManifest* manifest = update_task->manifest;
    const FuriHalFlashRawOptionByteData* device_data = furi_hal_flash_ob_get_raw_ptr();
    for(size_t idx = 0; idx < FURI_HAL_FLASH_OB_TOTAL_VALUES; ++idx) {
        update_task_set_progress(
            update_task, UpdateTaskStageProgress, idx * 100 / FURI_HAL_FLASH_OB_TOTAL_VALUES);
        const uint32_t ref_value = manifest->ob_reference.obs[idx].values.base;
        const uint32_t device_ob_value = device_data->obs[idx].values.base;
        const uint32_t device_ob_value_masked = device_ob_value &
                                                manifest->ob_compare_mask.obs[idx].values.base;
        if(ref_value != device_ob_value_masked) {
            match = false;
            FURI_LOG_E(
                TAG,
                "OB MISMATCH: #%d: real %08lX != %08lX (exp.), full %08lX",
                idx,
                device_ob_value_masked,
                ref_value,
                device_ob_value);

            bool can_patch = ((device_ob_value_masked ^ ref_value) &
                              manifest->ob_write_mask.obs[idx].values.base) != 0;

            if(can_patch) {
                const uint32_t patched_value =
                    /* Bits non modifiables depuis valeur réelle */
                    (device_ob_value & ~(manifest->ob_write_mask.obs[idx].values.base)) |
                    /* Bits modifiables depuis référence */
                    (manifest->ob_reference.obs[idx].values.base &
                     manifest->ob_write_mask.obs[idx].values.base);

                FURI_LOG_W(TAG, "Fixing up OB byte #%d to %08lX", idx, patched_value);
                ob_dirty = true;

                bool is_fixed = furi_hal_flash_ob_set_word(idx, patched_value) &&
                                ((device_data->obs[idx].values.base &
                                  manifest->ob_compare_mask.obs[idx].values.base) == ref_value);

                if(!is_fixed) {
                    /* État invalide même après correction bits modifiables */

                    FURI_LOG_W(
                        TAG,
                        "OB #%d is FUBAR (fixed&masked %08lX, not %08lX)",
                        idx,
                        patched_value,
                        ref_value);
                }
            }
        } else {
            FURI_LOG_D(
                TAG,
                "OB MATCH: #%d: real %08lX == %08lX (exp.)",
                idx,
                device_ob_value_masked,
                ref_value);
        }
    }
    if(!match) {
        update_task_set_progress(update_task, UpdateTaskStageOBError, 0);
    }

    if(ob_dirty) {
        FURI_LOG_W(TAG, "OBs were changed, applying");
        furi_hal_flash_ob_apply();
    }
    return match;
}

int32_t update_task_worker_flash_writer(void* context) {
    furi_assert(context);
    UpdateTask* update_task = context;
    bool success = false;

    do {
        CHECK_RESULT(update_task_parse_manifest(update_task));

        if(update_task->state.groups & UpdateTaskStageGroupRadio) {
            CHECK_RESULT(update_task_manage_radiostack(update_task));
        }

        if(update_task->state.groups & UpdateTaskStageGroupOptionBytes) {
            CHECK_RESULT(update_task_validate_optionbytes(update_task));
        }

        if(update_task->state.groups & UpdateTaskStageGroupFirmware) {
            CHECK_RESULT(update_task_write_dfu(update_task));
        }

        furi_hal_rtc_set_boot_mode(FuriHalRtcBootModePostUpdate);
        /* Nettoyer int avant restauration backup au prochain boot */
        furi_hal_rtc_set_flag(FuriHalRtcFlagStorageFormatInternal);
#ifdef FURI_NDEBUG
        // Production
        furi_hal_rtc_set_log_level(FuriLogLevelDefault);
        furi_hal_rtc_reset_flag(FuriHalRtcFlagDebug);
        furi_hal_rtc_reset_flag(FuriHalRtcFlagLegacySleep);
        furi_hal_rtc_set_heap_track_mode(FuriHalRtcHeapTrackModeNone);
#endif
        update_task_set_progress(update_task, UpdateTaskStageCompleted, 100);
        success = true;
    } while(false);

    if(!success) {
        update_task_set_progress(update_task, UpdateTaskStageError, 0);
        return UPDATE_TASK_FAILED;
    }

    return UPDATE_TASK_NOERR;
}
