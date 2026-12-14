/* Worker expansion privé, start détection, stop déconnexion/err */

#pragma once

#include <furi_hal_serial_types.h>

/** Type opaque worker expansion */
typedef struct ExpansionWorker ExpansionWorker;

typedef void (*ExpansionWorkerCallback)(void* context);

ExpansionWorker* expansion_worker_alloc(FuriHalSerialId serial_id);

void expansion_worker_free(ExpansionWorker* instance);

/* Callback disconnect exclut arrêt via expansion_worker_stop */
void expansion_worker_set_callback(
    ExpansionWorker* instance,
    ExpansionWorkerCallback callback,
    void* context);

void expansion_worker_start(ExpansionWorker* instance);

/* Stop explicite ne déclenche pas callback */

void expansion_worker_stop(ExpansionWorker* instance);
