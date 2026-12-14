#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Helpers OS, config et démarrage du tick timer */

void furi_hal_os_init(void);

/* Avance le compteur de ticks OS */
void furi_hal_os_tick(void);

#ifdef __cplusplus
}
#endif
