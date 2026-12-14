

#pragma once

#include <gui/modules/widget.h>

#include "nfc/nfc_app.h"
#include "nfc/nfc_app_i.h"

/** Indices submenu communs */
enum {
    SubmenuIndexCommonSave,
    SubmenuIndexCommonEmulate, /**< Option menu Emulate */
    SubmenuIndexCommonWrite,
    SubmenuIndexCommonEdit, /**< Option menu Edit */
    SubmenuIndexCommonInfo, /**< Option menu Info */
    SubmenuIndexCommonRename, /**< Option menu Rename */
    SubmenuIndexCommonDelete, /**< Option menu Delete */
    SubmenuIndexCommonRestore, /**< Option menu Restore */
    SubmenuIndexCommonMax, /**< Valeur spéciale, usage interne */
};

void nfc_protocol_support_common_submenu_callback(void* context, uint32_t index);

void nfc_protocol_support_common_widget_callback(
    GuiButtonType result,
    InputType type,
    void* context);

void nfc_protocol_support_common_byte_input_done_callback(void* context);

void nfc_protocol_support_common_text_input_done_callback(void* context);

void nfc_protocol_support_common_on_enter_empty(NfcApp* instance);

/* Handler vide renvoie toujours true */

bool nfc_protocol_support_common_on_event_empty(NfcApp* instance, SceneManagerEvent event);
