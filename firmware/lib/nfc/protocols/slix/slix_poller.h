#pragma once

#include "slix.h"

#include <nfc/nfc_poller.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SlixPoller SlixPoller;

typedef enum {
    SlixPollerEventTypeError, /**< Erreur lecture carte */
    SlixPollerEventTypePrivacyUnlockRequest,
    SlixPollerEventTypeReady,
} SlixPollerEventType;

/** Données contexte unlock privacy poller SLIX */
typedef struct {
    SlixPassword password; /**< Password privacy */
    bool password_set; /* Flag password configuré */
} SlixPollerEventDataPrivacyUnlockContext;

typedef union {
    SlixError error;
    SlixPollerEventDataPrivacyUnlockContext privacy_password; /**< Contexte event unlock privacy */
} SlixPollerEventData;

typedef struct {
    SlixPollerEventType type; /* Type d’événement émis */
    SlixPollerEventData* data; /* Données propres à l'événement */
} SlixPollerEvent;

/* Usage callback seulement, fwt en cycles carrier */
SlixError slix_poller_send_frame(
    SlixPoller* instance,
    const BitBuffer* tx_data,
    BitBuffer* rx_data,
    uint32_t fwt);

/* Usage callback seulement */
SlixError slix_poller_get_nxp_system_info(SlixPoller* instance, SlixSystemInfo* data);

/* Usage callback seulement */
SlixError slix_poller_read_signature(SlixPoller* instance, SlixSignature* data);

/* Usage callback seulement */
SlixError slix_poller_get_random_number(SlixPoller* instance, SlixRandomNumber* data);

/* Usage callback seulement */
SlixError slix_poller_set_password(
    SlixPoller* instance,
    SlixPasswordType type,
    SlixPassword password,
    SlixRandomNumber random_number);

#ifdef __cplusplus
}
#endif
