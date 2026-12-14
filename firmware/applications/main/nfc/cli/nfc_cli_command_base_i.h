#pragma once

#include "nfc_cli_command_base.h"
#include <toolbox/cli/cli_ansi.h>
#include <nfc/nfc.h>
#include <nfc/protocols/nfc_protocol.h>
#include "nfc_cli_command_processor.h"

/* Commandes CLI, fichiers commands/nfc_cli_command_<cmd>.c/h */
/* Ajoute header dans nfc_cli_commands.c + entrée tableau */
/* Inclure source dans plugin cli_nfc du manifest */
/* Descriptor direct, parsing/args à gérer manuellement */
/* ADD_NFC_CLI_COMMAND, processor gère parsing/help/err */
/* Déclare <name>_cmd dans header, puis actions et clés */
/* Shell direct déconseillé, sans parsing/help auto */

typedef struct {
    bool required : 1; /* Argument obligatoire, absence = erreur */
    bool parameter : 1; /* Argument exige valeur si marqué, sinon switch on/off */
    bool multivalue : 1; /* Argument peut accepter plusieurs valeurs après son nom */
} FURI_PACKED NfcCliKeyFeatureSupport;

struct NfcCliKeyDescriptor {
    NfcCliKeyFeatureSupport features; /**< Features définissant comportement de la clé */
    const char* long_name; /* Option longue, préfixe -- */
    const char* short_name; /* Option courte, préfixe - */
    const char* description;
    NfcCliArgParseCallback parse; /**< Callback de parsing */
};

/** Décrit l'action */
struct NfcCliActionDescriptor {
    const char* name; /* Action obligatoirement premier argument après commande */
    const char* description;
    size_t key_count;
    const NfcCliKeyDescriptor* keys;

    NfcCliActionHandlerCallback execute; /* Callback action après parsing réussi */
    NfcCliActionContextAlloc alloc; /**< Alloue contexte action pdt traitement commande */
    NfcCliActionContextFree free; /**< Libère contexte action */
    NfcCliActionContextCanReuse can_reuse; /**< Vérifie possibilité de réutiliser contexte */
};

/** Décrit la commande */
struct NfcCliCommandDescriptor {
    const char* name;
    const char* description;
    size_t action_count;
    const NfcCliActionDescriptor** actions;
    CliCommandExecuteCallback callback;
};

/* Macro crée descriptor et callback vers command processor */

#define ADD_NFC_CLI_COMMAND(name, description, actions)                  \
    static void nfc_cli_command_##name##_callback(                       \
        PipeSide* pipe, FuriString* args, void* context);                \
                                                                         \
    const NfcCliCommandDescriptor name##_cmd = {                         \
        #name,                                                           \
        #description,                                                    \
        COUNT_OF(actions),                                               \
        actions,                                                         \
        nfc_cli_command_##name##_callback,                               \
    };                                                                   \
                                                                         \
    static void nfc_cli_command_##name##_callback(                       \
        PipeSide* pipe, FuriString* args, void* context) {               \
        nfc_cli_command_processor_run(&name##_cmd, pipe, args, context); \
    }
