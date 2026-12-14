#pragma once

#include "protocol_dallas_base.h"

typedef enum {
    iButtonProtocolDS1990,
    iButtonProtocolDS1992,
    iButtonProtocolDS1996,
    iButtonProtocolDS1971,
    /* Ajouter nouveaux protocoles 1-Wire ici */

    /* Protocole 1-Wire générique par défaut */
    iButtonProtocolDSGeneric,
    iButtonProtocolDSMax,
} iButtonProtocolDallas;

extern const iButtonProtocolDallasBase* const ibutton_protocols_dallas[];
