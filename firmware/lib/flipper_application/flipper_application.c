#include "flipper_application.h"
#include "elf/elf_file.h"
#include <notification/notification_messages.h>
#include "application_assets.h"
#include <loader/firmware_api/firmware_api.h>

#include <m-list.h>

#ifdef WEAVE_NATIVE_FAP_AUTH
#include "weave_fap_auth.h"
#ifndef WEAVE_NATIVE_FAP_ROOT_HEX
#error "WEAVE_NATIVE_FAP_AUTH requires an explicit Ed25519 public key"
#endif
#define WEAVE_AUTH_STRING_I(x) #x
#define WEAVE_AUTH_STRING(x) WEAVE_AUTH_STRING_I(x)
static const char weave_fap_root[] = WEAVE_AUTH_STRING(WEAVE_NATIVE_FAP_ROOT_HEX);
_Static_assert(sizeof(weave_fap_root) == 65U, "FAP root must contain 64 hex digits");
#endif

#ifdef WEAVE_RESTRICTED_FAP
#include "weave_fap_restricted.h"
#if !defined(WEAVE_EXPERIMENTAL_MPU_TASKS) || !defined(WEAVE_NATIVE_FAP_AUTH)
#error "Restricted FAP mode requires MPU and signed FAP admission"
#endif
#endif

#define TAG "Fap"

struct FlipperApplication {
    ELFDebugInfo state;
    FlipperApplicationManifest manifest;
    ELFFile* elf;
#ifdef WEAVE_NATIVE_FAP_AUTH
    Storage* storage;
#endif
#ifdef WEAVE_RESTRICTED_FAP
    WeaveFapIso isolated;
#endif
    FuriThread* thread;
    void* ep_thread_args;
    bool preload_attempted;
    bool ready_to_map;
    bool mapped;
};

LIST_DEF(FlipperApplicationList, const FlipperApplication*, M_POD_OPLIST); // NOLINT

FlipperApplicationList_t flipper_application_loaded_app_list = {0};
#ifndef WEAVE_RESTRICTED_FAP
static bool flipper_application_loaded_app_list_initialized = false;

static void flipper_application_list_add_app(const FlipperApplication* app) {
    furi_check(app);

    if(!flipper_application_loaded_app_list_initialized) {
        FlipperApplicationList_init(flipper_application_loaded_app_list);
        flipper_application_loaded_app_list_initialized = true;
    }
    FlipperApplicationList_push_back(flipper_application_loaded_app_list, app);
}

static void flipper_application_list_remove_app(const FlipperApplication* app) {
    furi_check(flipper_application_loaded_app_list_initialized);
    furi_check(app);

    FlipperApplicationList_it_t it;
    for(FlipperApplicationList_it(it, flipper_application_loaded_app_list);
        !FlipperApplicationList_end_p(it);
        FlipperApplicationList_next(it)) {
        if(*FlipperApplicationList_ref(it) == app) {
            FlipperApplicationList_remove(flipper_application_loaded_app_list, it);
            break;
        }
    }
}

#endif

FlipperApplication*
    flipper_application_alloc(Storage* storage, const ElfApiInterface* api_interface) {
    furi_check(storage);
    furi_check(api_interface);

    FlipperApplication* app = malloc(sizeof(FlipperApplication));
    memset(app, 0, sizeof(*app));
    app->elf = elf_file_alloc(storage, api_interface);
#ifdef WEAVE_NATIVE_FAP_AUTH
    app->storage = storage;
#endif
    app->thread = NULL;
    app->ep_thread_args = NULL;

    return app;
}

bool flipper_application_is_plugin(FlipperApplication* app) {
    furi_check(app);
    return app->manifest.stack_size == 0;
}

void flipper_application_free(FlipperApplication* app) {
    furi_check(app);

    if(app->thread) {
        furi_thread_join(app->thread);
        furi_thread_free(app->thread);
    }

#ifdef WEAVE_RESTRICTED_FAP
    weave_fap_iso_free(&app->isolated);
#else
    if(app->mapped) {
        flipper_application_list_remove_app(app);
    }
#endif

    elf_file_clear_debug_info(&app->state);

#ifndef WEAVE_RESTRICTED_FAP
    if(elf_file_is_init_complete(app->elf)) {
        elf_file_call_fini(app->elf);
    }
#endif

    elf_file_free(app->elf);

    if(app->ep_thread_args) {
        free(app->ep_thread_args);
        app->ep_thread_args = NULL;
    }

    free(app);
}

static FlipperApplicationPreloadStatus
    flipper_application_validate_manifest(FlipperApplication* app) {
    if(!flipper_application_manifest_is_valid(&app->manifest)) {
        return FlipperApplicationPreloadStatusInvalidManifest;
    }

    if(!flipper_application_manifest_is_target_compatible(&app->manifest)) {
        return FlipperApplicationPreloadStatusTargetMismatch;
    }

    /* FAP portable : l'API majeure est ignorée, les imports restent résolus par nom. */
    if(!elf_file_section_absent(app->elf, ".note.weaveportable")) {
        return FlipperApplicationPreloadStatusSuccess;
    }

    if(!flipper_application_manifest_is_too_old(
           &app->manifest, elf_file_get_api_interface(app->elf))) {
        return FlipperApplicationPreloadStatusApiTooOld;
    }

    if(!flipper_application_manifest_is_too_new(
           &app->manifest, elf_file_get_api_interface(app->elf))) {
        return FlipperApplicationPreloadStatusApiTooNew;
    }

    return FlipperApplicationPreloadStatusSuccess;
}

#ifndef WEAVE_RESTRICTED_FAP
/* Contexte const char* interdit : perte du qualifier const */
typedef struct {
    const char* path;
} FlipperApplicationPreloadAssetsContext;

static bool flipper_application_process_assets_section(
    File* file,
    size_t offset,
    size_t size,
    void* context) {
    FlipperApplicationPreloadAssetsContext* preload_context = context;
    return flipper_application_assets_load(file, preload_context->path, offset, size);
}

#endif

#ifdef WEAVE_NATIVE_FAP_AUTH
/* Read exactly one detached authorization record before opening executable
 * bytes. The verified ELF reader binds every subsequent read to this digest.
 * A caller-provided digest never overrides the firmware's signing policy. */
static bool flipper_application_authorize(FlipperApplication* app, const char* path,
    const uint8_t* expected, uint8_t digest[32]) {
    uint8_t key[32], record[WEAVE_FAP_AUTH_SIZE];
    if(!path || !*path || strlen(path) > 512U ||
       !weave_fap_auth_parse_key(weave_fap_root, key)) return false;
    FuriString* signature_path = furi_string_alloc_set(path);
    furi_string_cat(signature_path, ".sig");
    File* signature = storage_file_alloc(app->storage);
    const bool read = storage_file_open(signature, furi_string_get_cstr(signature_path),
        FSAM_READ, FSOM_OPEN_EXISTING) &&
        storage_file_size(signature) == sizeof(record) &&
        storage_file_read(signature, record, sizeof(record)) == sizeof(record) &&
        storage_file_size(signature) == sizeof(record);
    storage_file_free(signature);
    furi_string_free(signature_path);
    return read && weave_fap_auth_verify_task(record, key, expected, digest);
}
#endif

static FlipperApplicationPreloadStatus
    flipper_application_load(FlipperApplication* app, const char* path, bool load_full,
        const uint8_t* expected) {
    /* A failed or metadata-only instance cannot be reused for execution. */
    if(app->preload_attempted) return FlipperApplicationPreloadStatusInvalidFile;
    app->preload_attempted = true;
    const uint8_t* load_digest = expected;
#ifdef WEAVE_NATIVE_FAP_AUTH
    uint8_t authorized_digest[32];
    if(load_full) {
        if(!flipper_application_authorize(app, path, expected, authorized_digest))
            return FlipperApplicationPreloadStatusInvalidFile;
        load_digest = authorized_digest;
    }
#endif
    if(!(load_digest ? elf_file_open_verified(app->elf, path, load_digest) : elf_file_open(app->elf, path))) {
        return FlipperApplicationPreloadStatusInvalidFile;
    }

    /* Reject incompatible metadata before allocating executable sections or
     * extracting assets to persistent storage. */
    if(!elf_file_read_section(app->elf, ".fapmeta", &app->manifest, sizeof(app->manifest))) {
        return FlipperApplicationPreloadStatusInvalidFile;
    }
    app->manifest.name[sizeof(app->manifest.name) - 1U] = '\0';
    if(app->manifest.has_icon != 0 && app->manifest.has_icon != 1)
        return FlipperApplicationPreloadStatusInvalidManifest;
    if(expected && !flipper_application_is_plugin(app))
        return FlipperApplicationPreloadStatusInvalidManifest;
    const FlipperApplicationPreloadStatus validation = flipper_application_validate_manifest(app);
    if(validation != FlipperApplicationPreloadStatusSuccess || !load_full) return validation;

#ifdef WEAVE_RESTRICTED_FAP
    /* No legacy ELF execution or fallback in this profile, even for plugins. */
    if(flipper_application_is_plugin(app) ||
       !weave_fap_iso_load(&app->isolated,app->elf,app->manifest.stack_size))
        return FlipperApplicationPreloadStatusInvalidFile;
    app->ready_to_map=true;
    return FlipperApplicationPreloadStatusSuccess;
#else
    /* Never run the legacy template of a restricted payload in this build. */
    if(!elf_file_section_absent(app->elf,".weaveiso"))
        return FlipperApplicationPreloadStatusInvalidFile;
    const ElfLoadSectionTableResult load_result = elf_file_load_section_table(app->elf);
    if(load_result != ElfLoadSectionTableResultSuccess) {
        return load_result == ElfLoadSectionTableResultNoMemory ?
                   FlipperApplicationPreloadStatusNotEnoughMemory : FlipperApplicationPreloadStatusInvalidFile;
    }
    FlipperApplicationPreloadAssetsContext preload_context = {.path = path};
    if(elf_process_section(app->elf, ".fapassets", flipper_application_process_assets_section,
           &preload_context) == ElfProcessSectionResultCannotProcess) {
        return FlipperApplicationPreloadStatusInvalidFile;
    }
    app->ready_to_map = true;
    return FlipperApplicationPreloadStatusSuccess;
#endif
}

/* Parse headers, load manifest */
FlipperApplicationPreloadStatus
    flipper_application_preload_manifest(FlipperApplication* app, const char* path) {
    furi_check(app);
    furi_check(path);

    return flipper_application_load(app, path, false, NULL);
}

/* Parse headers, load full file */
FlipperApplicationPreloadStatus
    flipper_application_preload(FlipperApplication* app, const char* path) {
    furi_check(app);
    furi_check(path);

    return flipper_application_load(app, path, true, NULL);
}

FlipperApplicationPreloadStatus flipper_application_preload_verified(
    FlipperApplication* app, const char* path, const uint8_t* expected) {
    if(!app || !path || !expected) return FlipperApplicationPreloadStatusInvalidFile;
    return flipper_application_load(app, path, true, expected);
}

const FlipperApplicationManifest* flipper_application_get_manifest(FlipperApplication* app) {
    furi_check(app);
    return &app->manifest;
}

FlipperApplicationLoadStatus flipper_application_map_to_memory(FlipperApplication* app) {
    furi_check(app);

    if(!app->ready_to_map || app->mapped) return FlipperApplicationLoadStatusUnspecifiedError;
    app->ready_to_map = false;
#ifdef WEAVE_RESTRICTED_FAP
    if(!app->isolated.arena.allocation) return FlipperApplicationLoadStatusUnspecifiedError;
    app->mapped=true;
    return FlipperApplicationLoadStatusSuccess;
#else
    ELFFileLoadStatus status = elf_file_load_sections(app->elf);

    switch(status) {
    case ELFFileLoadStatusSuccess:
        elf_file_init_debug_info(app->elf, &app->state);
        flipper_application_list_add_app(app);
        app->mapped = true;
        return FlipperApplicationLoadStatusSuccess;
    case ELFFileLoadStatusMissingImports:
        return FlipperApplicationLoadStatusMissingImports;
    default:
        return FlipperApplicationLoadStatusUnspecifiedError;
    }
#endif
}

static int32_t flipper_application_thread(void* context) {
    furi_check(context);
    FlipperApplication* app = (FlipperApplication*)context;

#ifdef WEAVE_RESTRICTED_FAP
    return weave_fap_iso_run(&app->isolated,app->ep_thread_args);
#else
    elf_file_call_init(app->elf);

    FlipperApplicationEntryPoint entry_point = elf_file_get_entry_point(app->elf);
    int32_t ret_code = entry_point(app->ep_thread_args);

    elf_file_call_fini(app->elf);

    /* Attendre notifications RAM terminées */
    NotificationApp* notifications = furi_record_open(RECORD_NOTIFICATION);
    notification_message_block(notifications, &sequence_empty);
    furi_record_close(RECORD_NOTIFICATION);

    return ret_code;
#endif
}

FuriThread* flipper_application_alloc_thread(FlipperApplication* app, const char* args) {
    furi_check(app);
    furi_check(app->mapped);
    furi_check(app->thread == NULL);
    furi_check(!flipper_application_is_plugin(app));

    if(app->ep_thread_args) {
        free(app->ep_thread_args);
    }

    if(args) {
        app->ep_thread_args = strdup(args);
    } else {
        app->ep_thread_args = NULL;
    }

    const FlipperApplicationManifest* manifest = flipper_application_get_manifest(app);
    app->thread = furi_thread_alloc_ex(
        manifest->name,
#ifdef WEAVE_RESTRICTED_FAP
        (app->isolated.capabilities & WEAVE_MPU_CAP_LOCAL) ? 8192U : 4096U, /* Kernel-owned coordinator. */
#else
        manifest->stack_size,
#endif
        flipper_application_thread, app);

    return app->thread;
}

const char* flipper_application_preload_status_to_string(FlipperApplicationPreloadStatus status) {
    switch(status) {
    case FlipperApplicationPreloadStatusSuccess:
        return "Success";
    case FlipperApplicationPreloadStatusInvalidFile:
        return "Invalid file";
    case FlipperApplicationPreloadStatusNotEnoughMemory:
        return "Not enough memory";
    case FlipperApplicationPreloadStatusInvalidManifest:
        return "Invalid file manifest";
    case FlipperApplicationPreloadStatusApiTooOld:
        return "Update Application to use with this Firmware (ApiTooOld)";
    case FlipperApplicationPreloadStatusApiTooNew:
        return "Update Firmware to use with this Application (ApiTooNew)";
    case FlipperApplicationPreloadStatusTargetMismatch:
        return "Hardware target mismatch";
    }

    return "Unknown error";
}

const char* flipper_application_load_status_to_string(FlipperApplicationLoadStatus status) {
    switch(status) {
    case FlipperApplicationLoadStatusSuccess:
        return "Success";
    case FlipperApplicationLoadStatusUnspecifiedError:
        return "Unknown error";
    case FlipperApplicationLoadStatusMissingImports:
        return "Update Firmware to use with this Application (MissingImports)";
    }

    return "Unknown error";
}

const FlipperAppPluginDescriptor*
    flipper_application_plugin_get_descriptor(FlipperApplication* app) {
    furi_check(app);

#ifdef WEAVE_RESTRICTED_FAP
    return NULL;
#else
    if(!app->mapped || !flipper_application_is_plugin(app)) {
        return NULL;
    }

    if(!elf_file_is_init_complete(app->elf)) {
        elf_file_call_init(app->elf);
    }

    typedef const FlipperAppPluginDescriptor* (*get_lib_descriptor_t)(void);
    get_lib_descriptor_t lib_ep = elf_file_get_entry_point(app->elf);
    furi_check(lib_ep);

    const FlipperAppPluginDescriptor* lib_descriptor = lib_ep();
    if(!lib_descriptor || !lib_descriptor->appid || !lib_descriptor->entry_point) return NULL;

    FURI_LOG_D(
        TAG,
        "Library for %s, API v. %lu loaded",
        lib_descriptor->appid,
        lib_descriptor->ep_api_version);

    return lib_descriptor;
#endif
}

bool flipper_application_load_name_and_icon(
    FuriString* path,
    Storage* storage,
    uint8_t** icon_ptr,
    FuriString* item_name) {
    furi_check(path);
    furi_check(storage);
    furi_check(icon_ptr);
    furi_check(item_name);

    FlipperApplication* app = flipper_application_alloc(storage, firmware_api_interface);

    FlipperApplicationPreloadStatus preload_res =
        flipper_application_preload_manifest(app, furi_string_get_cstr(path));

    bool load_success = false;

    if(preload_res == FlipperApplicationPreloadStatusSuccess) {
        const FlipperApplicationManifest* manifest = flipper_application_get_manifest(app);
        if(manifest->has_icon) {
            memcpy(*icon_ptr, manifest->icon, FAP_MANIFEST_MAX_ICON_SIZE);
        }
        furi_string_set(item_name, manifest->name);
        load_success = true;
    } else {
        FURI_LOG_E(TAG, "Failed to preload %s", furi_string_get_cstr(path));
        load_success = false;
    }

    flipper_application_free(app);
    return load_success;
}