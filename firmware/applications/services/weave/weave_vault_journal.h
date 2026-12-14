#pragma once
#include "weave_security.h"
#include <storage/storage.h>
/* Enveloppe 2 slots, digest détecte écritures partielles, pas attaquants, AAD/GCM au vault */
#define WEAVE_VAULT_RECORD_MAX (52U + WEAVE_SECRET_MAX_SIZE)
WeaveSecurityResult weave_vault_read(Storage* storage, const char* path,
    uint8_t* record, size_t* size);
WeaveSecurityResult weave_vault_write(Storage* storage, const char* path,
    const uint8_t* record, size_t size, bool create_only);
WeaveSecurityResult weave_vault_remove(Storage* storage, const char* path);
/* Contrôle quota et écriture journal sous le même vault_mutex */
WeaveSecurityResult weave_vault_write_scoped(Storage* storage, const char* owner_dir,
    const char* path, const uint8_t* record, size_t size, bool create_only);
