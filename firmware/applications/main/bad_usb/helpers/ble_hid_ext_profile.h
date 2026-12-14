#pragma once

#include <ble_profile/extra_profiles/hid_profile.h>

/* Paramètres profil optionnels via FuriHalBleProfileParams */

typedef struct {
    char name[FURI_HAL_BT_ADV_NAME_LENGTH]; /**< Nom complet du device */
    uint8_t mac[GAP_MAC_ADDR_SIZE]; /**< Adresse complète du device */
    bool bonding;
    GapPairing pairing; /**< Méthode de sécurité d'appairage */
} BleProfileHidExtParams;

/** Descripteur du profil clavier HID */
extern const FuriHalBleProfileTemplate* ble_profile_hid_ext;
