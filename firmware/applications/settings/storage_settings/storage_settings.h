#pragma once
#include <furi.h>
#include <gui/gui.h>
#include <gui/view.h>
#include <gui/view_dispatcher.h>
#include <gui/scene_manager.h>
#include <assets_icons.h>
#include <notification/notification_messages.h>

#include <gui/modules/submenu.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/popup.h>

#include <storage/storage.h>
#include <storage/storage_sd_api.h>

#include "scenes/storage_settings_scene.h"

#include <settings_helpers/submenu_based.h>

#define STORAGE_SETTINGS_MOUNT_INDEX 1

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    // Records
    Gui* gui;
    NotificationApp* notification;
    Storage* fs_api;

    // Gestion des vues
    SceneManager* scene_manager;
    ViewDispatcher* view_dispatcher;

    // Modules de vue
    Submenu* submenu;
    DialogEx* dialog_ex;

    // Texte
    FuriString* text_string;

    // Helpers
    SubmenuSettingsHelperDescriptor* helper_descriptor;
    SubmenuSettingsHelper* settings_helper;
} StorageSettings;

typedef enum {
    StorageSettingsViewSubmenu,
    StorageSettingsViewDialogEx,
} StorageSettingsView;

#ifdef __cplusplus
}
#endif
