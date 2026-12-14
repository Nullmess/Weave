

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NfcDeviceNameTypeFull, /**< Nom complet (verbose) */
    NfcDeviceNameTypeShort, /**< Nom court */
} NfcDeviceNameType;

/* Type opaque données NFC spécifiques au protocole */

typedef void NfcDeviceData;

#ifdef __cplusplus
}
#endif
