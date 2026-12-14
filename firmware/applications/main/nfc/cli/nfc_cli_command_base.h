#pragma once

#include <furi.h>
#include <toolbox/cli/cli_command.h>
#include <nfc/nfc.h>

/* Contexte action créé avant exécution, géré par callbacks */

typedef void NfcCliActionContext;

typedef NfcCliActionContext* (*NfcCliActionContextAlloc)(Nfc* nfc);

typedef void (*NfcCliActionContextFree)(NfcCliActionContext* action_ctx);

/* Réutilisation context selon action, ex raw keep_field */

typedef bool (*NfcCliActionContextCanReuse)(NfcCliActionContext* ctx);

/* Pipe shell utilisable pour terminaison commande */

typedef void (*NfcCliActionHandlerCallback)(PipeSide* pipe, NfcCliActionContext* ctx);

/* Parser obligatoire par clé, false bloque exécution et affiche err */

typedef bool (*NfcCliArgParseCallback)(FuriString* value, NfcCliActionContext* ctx);

typedef struct NfcCliKeyDescriptor NfcCliKeyDescriptor;

typedef struct NfcCliActionDescriptor NfcCliActionDescriptor;

typedef struct NfcCliCommandDescriptor NfcCliCommandDescriptor;
