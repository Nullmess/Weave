#pragma once

/* Driver USB privé firmware pour le broker Weave, pas de callback en ISR, I/O en polling */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <furi_hal_usb.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FuriHalWeaveUsbHid = 0,
    FuriHalWeaveUsbCcid = 1,
} FuriHalWeaveUsbChannel;

#define FURI_HAL_WEAVE_USB_HID_SIZE 64U
#define FURI_HAL_WEAVE_USB_CCID_SIZE 271U
#define FURI_HAL_WEAVE_USB_HID_DESCRIPTOR_MAX 192U

extern FuriHalUsbInterface usb_weave_cdc;
/* Mode CDC dédié, -2 déconnecté, -1 pas prêt, sinon octets, paquet RX vide non-data */
bool furi_hal_weave_cdc_connected(void);
int32_t furi_hal_weave_cdc_receive(uint8_t* data, size_t capacity);
int32_t furi_hal_weave_cdc_transmit(const uint8_t* data, size_t size);
extern FuriHalUsbInterface usb_weave_hid;
extern FuriHalUsbInterface usb_weave_ccid;
extern FuriHalUsbInterface usb_weave_composite;

/* Config descriptor HID borné avant switch, NULL = CTAP/FIDO 64 octets, broker seul */
bool furi_hal_weave_usb_configure_hid(
    const uint8_t* descriptor, size_t size, uint8_t packet_size);
/* Privé, seulement avant switch vers un mode USB Weave */
bool furi_hal_weave_usb_configure_ccid(uint8_t pin_support);
bool furi_hal_weave_usb_notify_card(bool present);
bool furi_hal_weave_usb_connected(void);
/* Retour false si pas de frame ou capacité trop petite */
bool furi_hal_weave_usb_receive(
    FuriHalWeaveUsbChannel channel, uint8_t* data, size_t capacity, size_t* size);
/* Transfert en file, false si occupé, déconnecté ou longueur de frame invalide */
bool furi_hal_weave_usb_transmit(
    FuriHalWeaveUsbChannel channel, const uint8_t* data, size_t size);

#ifdef __cplusplus
}
#endif
