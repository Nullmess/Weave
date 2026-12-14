#pragma once

#include <furi_ble/profile_interface.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Paramètres profil optionnels via FuriHalBleProfileParams */

typedef struct {
    const char* device_name_prefix; /* Préfixe nom device < 8 caractères */
    uint16_t mac_xor; /* Masque XOR adresse pour unicité */
} BleProfileHidParams;

/** Descripteur du profil clavier HID */
extern const FuriHalBleProfileTemplate* ble_profile_hid;

/* Code bouton HID */

bool ble_profile_hid_kb_press(FuriHalBleProfileBase* profile, uint16_t button);

/* Code bouton HID */

bool ble_profile_hid_kb_release(FuriHalBleProfileBase* profile, uint16_t button);

/* Relâche toutes touches, true si réussi */

bool ble_profile_hid_kb_release_all(FuriHalBleProfileBase* profile);

bool ble_profile_hid_consumer_key_press(FuriHalBleProfileBase* profile, uint16_t button);

bool ble_profile_hid_consumer_key_release(FuriHalBleProfileBase* profile, uint16_t button);

bool ble_profile_hid_consumer_key_release_all(FuriHalBleProfileBase* profile);

bool ble_profile_hid_mouse_move(FuriHalBleProfileBase* profile, int8_t dx, int8_t dy);

bool ble_profile_hid_mouse_press(FuriHalBleProfileBase* profile, uint8_t button);

bool ble_profile_hid_mouse_release(FuriHalBleProfileBase* profile, uint8_t button);

bool ble_profile_hid_mouse_release_all(FuriHalBleProfileBase* profile);

/* Delta, nb de pas scroll */

bool ble_profile_hid_mouse_scroll(FuriHalBleProfileBase* profile, int8_t delta);

#ifdef __cplusplus
}
#endif
