#include "protocol_group_dallas_defs.h"

#include "protocol_ds1990.h"
#include "protocol_ds1992.h"
#include "protocol_ds1996.h"
#include "protocol_ds1971.h"
#include "protocol_ds_generic.h"

const iButtonProtocolDallasBase* const ibutton_protocols_dallas[] = {
    [iButtonProtocolDS1990] = &ibutton_protocol_ds1990,
    [iButtonProtocolDS1992] = &ibutton_protocol_ds1992,
    [iButtonProtocolDS1996] = &ibutton_protocol_ds1996,
    [iButtonProtocolDS1971] = &ibutton_protocol_ds1971,
    /* Ajouter nouveaux protocoles 1-Wire ici */

    /* Protocole 1-Wire générique par défaut */
    [iButtonProtocolDSGeneric] = &ibutton_protocol_ds_generic,
};
