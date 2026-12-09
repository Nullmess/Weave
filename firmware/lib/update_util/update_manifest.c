#include "update_manifest.h"
#include "update_path_policy.h"

#include <storage/storage.h>
#include <flipper_format/flipper_format.h>
#include <flipper_format/flipper_format_i.h>
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
#include <toolbox/path.h>
extern void* pvPortTryMalloc(size_t size, size_t reserve);
#endif

#define MANIFEST_KEY_INFO          "Info"
#define MANIFEST_KEY_TARGET        "Target"
#define MANIFEST_KEY_LOADER_FILE   "Loader"
#define MANIFEST_KEY_LOADER_CRC    "Loader CRC"
#define MANIFEST_KEY_DFU_FILE      "Firmware"
#define MANIFEST_KEY_RADIO_FILE    "Radio"
#define MANIFEST_KEY_RADIO_ADDRESS "Radio address"
#define MANIFEST_KEY_RADIO_VERSION "Radio version"
#define MANIFEST_KEY_RADIO_CRC     "Radio CRC"
#define MANIFEST_KEY_ASSETS_FILE   "Resources"
#define MANIFEST_KEY_OB_REFERENCE  "OB reference"
#define MANIFEST_KEY_OB_MASK       "OB mask"
#define MANIFEST_KEY_OB_WRITE_MASK "OB write mask"
#define MANIFEST_KEY_SPLASH_FILE   "Splashscreen"

UpdateManifest* update_manifest_alloc(void) {
    UpdateManifest* update_manifest = malloc(sizeof(UpdateManifest));
    memset(update_manifest, 0, sizeof(*update_manifest));
    update_manifest->version = furi_string_alloc();
    update_manifest->firmware_dfu_image = furi_string_alloc();
    update_manifest->radio_image = furi_string_alloc();
    update_manifest->staged_loader_file = furi_string_alloc();
    update_manifest->resource_bundle = furi_string_alloc();
    update_manifest->splash_file = furi_string_alloc();
    update_manifest->target = 0;
    update_manifest->manifest_version = 0;
    memset(update_manifest->ob_reference.bytes, 0, FURI_HAL_FLASH_OB_RAW_SIZE_BYTES);
    memset(update_manifest->ob_compare_mask.bytes, 0, FURI_HAL_FLASH_OB_RAW_SIZE_BYTES);
    memset(update_manifest->ob_write_mask.bytes, 0, FURI_HAL_FLASH_OB_RAW_SIZE_BYTES);
    update_manifest->valid = false;
    return update_manifest;
}

void update_manifest_free(UpdateManifest* update_manifest) {
    furi_assert(update_manifest);
    furi_string_free(update_manifest->version);
    furi_string_free(update_manifest->firmware_dfu_image);
    furi_string_free(update_manifest->radio_image);
    furi_string_free(update_manifest->staged_loader_file);
    furi_string_free(update_manifest->resource_bundle);
    furi_string_free(update_manifest->splash_file);
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
    free(update_manifest->boot_table);
#endif
    free(update_manifest);
}

static bool update_manifest_member_valid(const FuriString* name, bool optional) {
    const size_t n = furi_string_size(name);
    return (!n && optional) || update_path_component_valid(furi_string_get_cstr(name), n);
}

static bool
    update_manifest_init_from_ff(UpdateManifest* update_manifest, FlipperFormat* flipper_file) {
    furi_assert(update_manifest);
    furi_assert(flipper_file);

    /* Reinitialization must not reuse optional values from a prior parse. */
    furi_string_reset(update_manifest->version);
    furi_string_reset(update_manifest->staged_loader_file);
    furi_string_reset(update_manifest->firmware_dfu_image);
    furi_string_reset(update_manifest->radio_image);
    furi_string_reset(update_manifest->resource_bundle);
    furi_string_reset(update_manifest->splash_file);
    update_manifest->radio_address = 0;
    update_manifest->radio_crc = 0;
    memset(&update_manifest->radio_version, 0, sizeof(update_manifest->radio_version));
    memset(&update_manifest->ob_reference, 0, sizeof(update_manifest->ob_reference));
    memset(&update_manifest->ob_compare_mask, 0, sizeof(update_manifest->ob_compare_mask));
    memset(&update_manifest->ob_write_mask, 0, sizeof(update_manifest->ob_write_mask));
    FuriString* filetype;

    filetype = furi_string_alloc();
    update_manifest->valid =
        flipper_format_read_header(flipper_file, filetype, &update_manifest->manifest_version) &&
        furi_string_cmp_str(filetype, "Flipper firmware upgrade configuration") == 0 &&
        flipper_format_read_string(flipper_file, MANIFEST_KEY_INFO, update_manifest->version) &&
        flipper_format_read_uint32(
            flipper_file, MANIFEST_KEY_TARGET, &update_manifest->target, 1) &&
        flipper_format_read_string(
            flipper_file, MANIFEST_KEY_LOADER_FILE, update_manifest->staged_loader_file) &&
        flipper_format_read_hex(
            flipper_file,
            MANIFEST_KEY_LOADER_CRC,
            (uint8_t*)&update_manifest->staged_loader_crc,
            sizeof(uint32_t));
    furi_string_free(filetype);

    if(update_manifest->valid) {
        /* Champs dfu/radio/resources facultatifs et combinables */
        flipper_format_read_string(
            flipper_file, MANIFEST_KEY_DFU_FILE, update_manifest->firmware_dfu_image);
        flipper_format_read_string(
            flipper_file, MANIFEST_KEY_RADIO_FILE, update_manifest->radio_image);
        flipper_format_read_hex(
            flipper_file,
            MANIFEST_KEY_RADIO_ADDRESS,
            (uint8_t*)&update_manifest->radio_address,
            sizeof(uint32_t));
        flipper_format_read_hex(
            flipper_file,
            MANIFEST_KEY_RADIO_VERSION,
            update_manifest->radio_version.raw,
            sizeof(UpdateManifestRadioVersion));
        flipper_format_read_hex(
            flipper_file,
            MANIFEST_KEY_RADIO_CRC,
            (uint8_t*)&update_manifest->radio_crc,
            sizeof(uint32_t));
        flipper_format_read_string(
            flipper_file, MANIFEST_KEY_ASSETS_FILE, update_manifest->resource_bundle);

        flipper_format_read_hex(
            flipper_file,
            MANIFEST_KEY_OB_REFERENCE,
            update_manifest->ob_reference.bytes,
            FURI_HAL_FLASH_OB_RAW_SIZE_BYTES);
        flipper_format_read_hex(
            flipper_file,
            MANIFEST_KEY_OB_MASK,
            update_manifest->ob_compare_mask.bytes,
            FURI_HAL_FLASH_OB_RAW_SIZE_BYTES);
        flipper_format_read_hex(
            flipper_file,
            MANIFEST_KEY_OB_WRITE_MASK,
            update_manifest->ob_write_mask.bytes,
            FURI_HAL_FLASH_OB_RAW_SIZE_BYTES);

        flipper_format_read_string(
            flipper_file, MANIFEST_KEY_SPLASH_FILE, update_manifest->splash_file);

        update_manifest->valid =
            update_manifest_member_valid(update_manifest->staged_loader_file, false) &&
            update_manifest_member_valid(update_manifest->firmware_dfu_image, true) &&
            update_manifest_member_valid(update_manifest->radio_image, true) &&
            update_manifest_member_valid(update_manifest->resource_bundle, true) &&
            update_manifest_member_valid(update_manifest->splash_file, true) &&
            (!furi_string_empty(update_manifest->firmware_dfu_image) ||
             !furi_string_empty(update_manifest->radio_image) ||
             !furi_string_empty(update_manifest->resource_bundle));
    }

    return update_manifest->valid;
}

/* Masks identiques par paire value/inverted requis */
static bool ob_data_check_mask_valid(const FuriHalFlashRawOptionByteData* mask) {
    bool mask_valid = true;
    for(size_t idx = 0; mask_valid && (idx < FURI_HAL_FLASH_OB_TOTAL_VALUES); ++idx) {
        mask_valid &= mask->obs[idx].values.base == mask->obs[idx].values.complementary_value;
    }
    return mask_valid;
}

/* Références sans bits non masqués requises */
static bool ob_data_check_masked_values_valid(
    const FuriHalFlashRawOptionByteData* data,
    const FuriHalFlashRawOptionByteData* mask) {
    bool valid = true;
    for(size_t idx = 0; valid && (idx < FURI_HAL_FLASH_OB_TOTAL_VALUES); ++idx) {
        valid &= (data->obs[idx].dword & mask->obs[idx].dword) == data->obs[idx].dword;
    }
    return valid;
}

bool update_manifest_has_obdata(UpdateManifest* update_manifest) {
    bool ob_data_valid = false;

    for(size_t idx = 0; !ob_data_valid && (idx < FURI_HAL_FLASH_OB_RAW_SIZE_BYTES); ++idx) {
        ob_data_valid |= update_manifest->ob_reference.bytes[idx] != 0;
    }
    // sanity checks
    ob_data_valid &= ob_data_check_mask_valid(&update_manifest->ob_write_mask);
    ob_data_valid &= ob_data_check_mask_valid(&update_manifest->ob_compare_mask);
    ob_data_valid &= ob_data_check_masked_values_valid(
        &update_manifest->ob_reference, &update_manifest->ob_compare_mask);
    return ob_data_valid;
}

#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
/* This format only authorizes CPU1 firmware. Never apply unsigned radio,
 * option-byte, resource or splash changes in the authenticated profile. */
bool update_manifest_boot_allowed(const UpdateManifest* m) {
    if(!m || !m->valid || m->manifest_version != 2U || m->target != 7U ||
       furi_string_empty(m->firmware_dfu_image) ||
       !furi_string_empty(m->radio_image) || !furi_string_empty(m->resource_bundle) ||
       !furi_string_empty(m->splash_file)) return false;
    for(size_t i = 0; i < FURI_HAL_FLASH_OB_RAW_SIZE_BYTES; ++i)
        if(m->ob_reference.bytes[i] || m->ob_compare_mask.bytes[i] || m->ob_write_mask.bytes[i]) return false;
    return true;
}
static bool boot_storage_read(File* f, const char* path, uint8_t* data, size_t capacity, size_t* size) {
    *size = 0;
    if(!storage_file_open(f, path, FSAM_READ, FSOM_OPEN_EXISTING)) return false;
    const uint64_t n = storage_file_size(f);
    bool ok = n && n <= capacity && storage_file_read(f, data, (size_t)n) == n;
    if(!storage_file_close(f)) ok = false;
    if(ok) *size = (size_t)n;
    return ok;
}
#endif

bool update_manifest_init(UpdateManifest* update_manifest, const char* manifest_filename) {
    update_manifest->valid = false;
    Storage* storage = furi_record_open(RECORD_STORAGE);
#ifdef WEAVE_BOOT_OTP_AUTHENTICATION
    free(update_manifest->boot_table);
    update_manifest->boot_table = NULL;
    WeaveBootTable* table = pvPortTryMalloc(sizeof(*table), 1024U);
    uint8_t* data = NULL;
    File* file = storage_file_alloc(storage);
    FuriString* path = furi_string_alloc();
    path_extract_dirname(manifest_filename, path);
    path_append(path, WEAVE_BOOT_TABLE_NAME);
    size_t length = 0;
    bool read = false;
    if(table && boot_storage_read(file, furi_string_get_cstr(path), table->bytes,
           sizeof(table->bytes), &table->size) && weave_boot_table_authorized(table) &&
       storage_file_open(file, manifest_filename, FSAM_READ, FSOM_OPEN_EXISTING)) {
        const uint64_t n = storage_file_size(file);
        if(n && n <= WEAVE_BOOT_MAX_MANIFEST) {
            length = (size_t)n;
            data = pvPortTryMalloc(length, 1024U);
            read = data && storage_file_read(file, data, length) == length;
        }
        if(!storage_file_close(file)) read = false;
    }
    if(read &&
       weave_boot_manifest_matches(table, data, length) &&
       update_manifest_init_mem(update_manifest, data, (uint16_t)length) &&
       update_manifest_boot_allowed(update_manifest)) {
        update_manifest->boot_table = table;
        table = NULL;
    } else update_manifest->valid = false;
    free(table);
    free(data);
    storage_file_free(file);
    furi_string_free(path);
#else
    FlipperFormat* flipper_file = flipper_format_file_alloc(storage);
    if(flipper_format_file_open_existing(flipper_file, manifest_filename)) {
        update_manifest_init_from_ff(update_manifest, flipper_file);
    }

    flipper_format_free(flipper_file);
#endif
    furi_record_close(RECORD_STORAGE);

    return update_manifest->valid;
}

bool update_manifest_init_mem(
    UpdateManifest* update_manifest,
    const uint8_t* manifest_data,
    const uint16_t length) {
    FlipperFormat* flipper_file = flipper_format_string_alloc();
    Stream* sstream = flipper_format_get_raw_stream(flipper_file);

    update_manifest->valid = false;
    if(stream_write(sstream, manifest_data, length) == length &&
       stream_seek(sstream, 0, StreamOffsetFromStart)) {
        update_manifest_init_from_ff(update_manifest, flipper_file);
    }

    flipper_format_free(flipper_file);

    return update_manifest->valid;
}
