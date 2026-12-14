#pragma once

#include <flipper_application/flipper_application.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PluginManager PluginManager;

typedef enum {
    PluginManagerErrorNone = 0,
    PluginManagerErrorLoaderError,
    PluginManagerErrorApplicationIdMismatch,
    PluginManagerErrorAPIVersionMismatch,
} PluginManagerError;

/* Filtres app ID/version, CompoundApiInterface pour API privées */

PluginManager* plugin_manager_alloc(
    const char* application_id,
    uint32_t api_version,
    const ElfApiInterface* api_interface);

/** Libère PluginManager */
void plugin_manager_free(PluginManager* manager);

PluginManagerError plugin_manager_load_single(PluginManager* manager, const char* path);
/* Vérifie SHA-256 attendu avant exec plugin, pas de fallback */
PluginManagerError plugin_manager_load_single_verified(
    PluginManager* manager, const char* path, const uint8_t* expected);

PluginManagerError plugin_manager_load_all(PluginManager* manager, const char* path);

uint32_t plugin_manager_get_count(PluginManager* manager);

const FlipperAppPluginDescriptor* plugin_manager_get(PluginManager* manager, uint32_t index);

const void* plugin_manager_get_ep(PluginManager* manager, uint32_t index);

#ifdef __cplusplus
}
#endif
