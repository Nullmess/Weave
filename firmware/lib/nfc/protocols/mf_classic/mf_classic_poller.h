#pragma once

#include "mf_classic.h"
#include <lib/nfc/protocols/iso14443_3a/iso14443_3a_poller.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MfClassicPoller MfClassicPoller;

typedef enum {
    MfClassicPollerEventTypeRequestMode, /* Mode à renseigner par application */

    MfClassicPollerEventTypeRequestReadSector, /* Poller demande données pour lecture secteur */

    MfClassicPollerEventTypeRequestSectorTrailer, /* Poller demande sector trailer pour écriture bloc */
    MfClassicPollerEventTypeRequestWriteBlock, /* Poller demande données pour écriture bloc */

    MfClassicPollerEventTypeRequestKey, /* Poller demande clé authentification secteur */
    MfClassicPollerEventTypeNextSector, /* Secteur suivant pendant attaque dictionnaire */
    MfClassicPollerEventTypeDataUpdate, /**< Poller met à jour data */
    MfClassicPollerEventTypeFoundKeyA, /**< Poller a trouvé clé A */
    MfClassicPollerEventTypeFoundKeyB, /**< Poller a trouvé clé B */
    MfClassicPollerEventTypeKeyAttackStart, /**< Poller démarre attaque clé */
    MfClassicPollerEventTypeKeyAttackStop, /**< Poller arrête attaque clé */
    MfClassicPollerEventTypeKeyAttackNextSector, /* Secteur suivant pendant attaque clé */

    MfClassicPollerEventTypeCardDetected, /**< Poller a détecté carte */
    MfClassicPollerEventTypeCardLost, /**< Poller a perdu carte */
    MfClassicPollerEventTypeSuccess, /**< Poller a réussi */
    MfClassicPollerEventTypeFail, /**< Poller a échoué */
} MfClassicPollerEventType;

/** Mode poller MfClassic */
typedef enum {
    MfClassicPollerModeRead, /**< Mode lecture poller */
    MfClassicPollerModeWrite, /**< Mode écriture poller */
    MfClassicPollerModeDictAttackStandard, /**< Mode dict attack poller */
    MfClassicPollerModeDictAttackCUID, /**< Mode dict attack CUID poller */
    MfClassicPollerModeDictAttackEnhanced, /**< Mode dict attack améliorée poller */
} MfClassicPollerMode;

/** Phase attaque nested poller MfClassic */
typedef enum {
    MfClassicNestedPhaseNone, /* Aucune attaque nested effectuée */
    MfClassicNestedPhaseAnalyzePRNG, /* Analyse nonces pour identifier PRNG faible */
    MfClassicNestedPhaseDictAttack, /* Recherche clés compatibles PRNG/parité des nonces */
    MfClassicNestedPhaseDictAttackVerify, /* Validation clé par authentification secteur */
    MfClassicNestedPhaseDictAttackResume, /* Reprise nested depuis dernière clé invalide */
    MfClassicNestedPhaseCalibrate, /* Calcul nonce plaintext ultérieur, PRNG faible seulement */
    MfClassicNestedPhaseRecalibrate, /* Collecte nonce plaintext pour attaque nested static encrypted */
    MfClassicNestedPhaseCollectNtEnc, /* Journaliser nonces nested pour récupération clés */
    MfClassicNestedPhaseFinished, /**< Attaque nested terminée */
} MfClassicNestedPhase;

/** Type PRNG MfClassic */
typedef enum {
    MfClassicPrngTypeUnknown, /* Tag non testé */
    MfClassicPrngTypeNoTag, /* Aucun tag détecté pendant test */
    MfClassicPrngTypeWeak, // PRNG faible, Nested standard
    MfClassicPrngTypeHard, // PRNG dur, Hardnested
} MfClassicPrngType;

/** Type backdoor auth MfClassic */
typedef enum {
    MfClassicBackdoorUnknown, /* Tag non testé */
    MfClassicBackdoorNone, /* Aucune backdoor observée */
    MfClassicBackdoorAuth1, /* Tag répond à backdoor auth V1 */
    MfClassicBackdoorAuth2, /* Backdoor V2, parfois chiffrement statique */
    MfClassicBackdoorAuth3, /* Backdoor V3, nonce chiffré statique */
} MfClassicBackdoor;

/* À remplir sur event RequestMode */

typedef struct {
    MfClassicPollerMode mode; /* Mode du poller */
    const MfClassicData* data; /* Données du poller */
} MfClassicPollerEventDataRequestMode;

/* Rempli par poller sur event NextSector */

typedef struct {
    uint8_t current_sector; /**< Numéro secteur courant */
} MfClassicPollerEventDataDictAttackNextSector;

/* Rempli par poller sur event DataUpdate */

typedef struct {
    uint8_t sectors_read;
    uint8_t keys_found;
    uint8_t current_sector; /**< Numéro secteur courant */
    MfClassicNestedPhase nested_phase; /**< Phase attaque nested */
    MfClassicPrngType prng_type; /* PRNG faible ou robuste */
    MfClassicBackdoor backdoor; /**< Type backdoor */
    uint16_t nested_target_key; /* Clé cible pour attaque nested */
    uint16_t
        msb_count; /* Nombre de MSB distincts en attaque Hardnested */
} MfClassicPollerEventDataUpdate;

/* À remplir sur event RequestKey */

typedef struct {
    MfClassicKey key; /* Clé du poller */
    MfClassicKeyType key_type; /* Type clé A/B pour attaque dictionnaire CUID */
    bool key_provided; /* Clé fournie */
} MfClassicPollerEventDataKeyRequest;

/* À remplir sur event RequestReadSector */

typedef struct {
    uint8_t sector_num;
    MfClassicKey key; /* Clé du poller */
    MfClassicKeyType key_type;
    bool key_provided; /* Clé fournie */
} MfClassicPollerEventDataReadSectorRequest;

/* À remplir sur event RequestSectorTrailer */

typedef struct {
    uint8_t sector_num;
    MfClassicBlock sector_trailer;
    bool sector_trailer_provided; /* Sector trailer fourni */
} MfClassicPollerEventDataSectorTrailerRequest;

/* À remplir sur event RequestWriteBlock */

typedef struct {
    uint8_t block_num;
    MfClassicBlock write_block;
    bool write_block_provided; /* Bloc fourni */
} MfClassicPollerEventDataWriteBlockRequest;

/* Rempli par poller sur event KeyAttackNextSector */

typedef struct {
    uint8_t current_sector; /**< Numéro secteur courant */
} MfClassicPollerEventKeyAttackData;

typedef union {
    MfClassicError error; /* Code erreur sur event MfClassicPollerEventTypeFail */
    MfClassicPollerEventDataRequestMode poller_mode; /**< Contexte mode poller */
    MfClassicPollerEventDataDictAttackNextSector next_sector_data; /**< Contexte next sector */
    MfClassicPollerEventDataKeyRequest key_request_data; /**< Contexte key request */
    MfClassicPollerEventDataUpdate data_update; /**< Contexte data update */
    MfClassicPollerEventDataReadSectorRequest
        read_sector_request_data;
    MfClassicPollerEventKeyAttackData key_attack_data; /**< Contexte key attack */
    MfClassicPollerEventDataSectorTrailerRequest sec_tr_data; /**< Contexte sector trailer request */
    MfClassicPollerEventDataWriteBlockRequest write_block_data;
} MfClassicPollerEventData;

typedef struct {
    MfClassicPollerEventType type; /**< Type event */
    MfClassicPollerEventData* data; /* Données propres à l'événement */
} MfClassicPollerEvent;

/* Usage callback seulement, backdoor_auth active auth backdoor */
MfClassicError mf_classic_poller_get_nt(
    MfClassicPoller* instance,
    uint8_t block_num,
    MfClassicKeyType key_type,
    MfClassicNt* nt,
    bool backdoor_auth);

/* Usage callback seulement, backdoor_auth active auth backdoor */
MfClassicError mf_classic_poller_get_nt_nested(
    MfClassicPoller* instance,
    uint8_t block_num,
    MfClassicKeyType key_type,
    MfClassicNt* nt,
    bool backdoor_auth);

/* Usage callback seulement, init état crypto */
MfClassicError mf_classic_poller_auth(
    MfClassicPoller* instance,
    uint8_t block_num,
    MfClassicKey* key,
    MfClassicKeyType key_type,
    MfClassicAuthContext* data,
    bool backdoor_auth);

/* Usage callback seulement, early_ret après nonce chiffré */
MfClassicError mf_classic_poller_auth_nested(
    MfClassicPoller* instance,
    uint8_t block_num,
    MfClassicKey* key,
    MfClassicKeyType key_type,
    MfClassicAuthContext* data,
    bool backdoor_auth,
    bool early_ret);

/* Usage callback seulement, Halt et reset état crypto */
MfClassicError mf_classic_poller_halt(MfClassicPoller* instance);

/* Usage callback seulement */
MfClassicError mf_classic_poller_read_block(
    MfClassicPoller* instance,
    uint8_t block_num,
    MfClassicBlock* data);

/* Usage callback seulement */
MfClassicError mf_classic_poller_write_block(
    MfClassicPoller* instance,
    uint8_t block_num,
    MfClassicBlock* data);

/* Usage callback seulement, résultat dans bloc transfert interne */
/* Value_transfer requis pour appliquer résultat au tag */
MfClassicError mf_classic_poller_value_cmd(
    MfClassicPoller* instance,
    uint8_t block_num,
    MfClassicValueCommand cmd,
    int32_t data);

/* Usage callback seulement, bloc rempli par value_cmd */
MfClassicError mf_classic_poller_value_transfer(MfClassicPoller* instance, uint8_t block_num);

/* Usage callback seulement, fwt en cycles carrier */
MfClassicError mf_classic_poller_send_standard_frame(
    MfClassicPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer,
    uint32_t fwt_fc);

/* Usage callback seulement, fwt en cycles carrier */
MfClassicError mf_classic_poller_send_frame(
    MfClassicPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer,
    uint32_t fwt_fc);

/* Usage callback seulement, fwt en cycles carrier */
/* TX, parité fournie, RX, données et parité reçues */
MfClassicError mf_classic_poller_send_custom_parity_frame(
    MfClassicPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer,
    uint32_t fwt_fc);

/* Usage callback seulement, TX plaintext, RX déchiffré, fwt carrier */
MfClassicError mf_classic_poller_send_encrypted_frame(
    MfClassicPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer,
    uint32_t fwt_fc);

#ifdef __cplusplus
}
#endif
