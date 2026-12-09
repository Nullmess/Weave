/** Weave USB device API for FAPs (v2, additive over v1).
 *
 * USB is one exclusive physical device. Acquire an explicit lease before using
 * HID (CTAP-sized 64 byte reports), CCID (raw CCID message frames), both,
 * or a dedicated CDC ACM serial port (64-byte chunks, no RPC/CLI traffic).
 * An active USB RPC session will cause BUSY, not be disconnected forcibly.
 * USB RPC is unavailable while a lease is active; BLE RPC remains independent.
 * Acquire requires on-device USB consent (once per app per boot).
 * Do not acquire from a Weave callback or GUI service thread. The lease
 * is scoped to the logical app ID and token. Release explicitly on every
 * path; the loader also attempts cleanup when a FAP exits.
 *
 * This is a transport API, not a FIDO2, PIV, smartcard, or security API.
 * CCID commands, ATR, slot state, APDU status, and CTAP are handled by the FAP.
 * Short APDUs only (261-byte payload, 10-byte CCID header).
 * Never use the pointer passed as `owner` as an authentication credential.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WEAVE_USB_API_VERSION 3U
#define WEAVE_USB_HID_REPORT_SIZE 64U
#define WEAVE_USB_CCID_FRAME_MAX 271U
#define WEAVE_USB_CDC_PACKET_SIZE 64U
#define WEAVE_USB_CCID_PIN_VERIFY 1U
#define WEAVE_USB_CCID_PIN_MODIFY 2U

typedef enum {
    WeaveUsbModeHid = 1,
    WeaveUsbModeCcid = 2,
    WeaveUsbModeHidCcid = 3,
    WeaveUsbModeCdc = 4, /* Exclusive CDC ACM byte stream; not the RPC port. */
} WeaveUsbMode;

typedef enum {
    WeaveUsbChannelHid = 0,
    WeaveUsbChannelCcid = 1,
    WeaveUsbChannelCdc = 2,
} WeaveUsbChannel;

typedef enum {
    WeaveUsbOk = 0,
    WeaveUsbBusy,
    WeaveUsbInvalid,
    WeaveUsbNotOwner,
    WeaveUsbDisconnected,
    WeaveUsbNoData,
    WeaveUsbDenied,
} WeaveUsbResult;

/* Optional HID configuration; descriptor memory is copied into firmware.
 * For a custom report descriptor, report_size is the maximum report length
 * (1..64). NULL uses the built-in 64-byte CTAP-compatible HID descriptor.
 * Custom HID works in HID and HID+CCID modes. */
WeaveUsbResult weave_usb_acquire_ex(
    void* owner, WeaveUsbMode mode, const uint8_t* hid_report_descriptor,
    size_t hid_descriptor_size, uint8_t report_size);

/* Opt in to CCID bPINSupport before enumeration. The FAP must implement
 * PC_to_RDR_Secure (0x69), local PIN entry and correct CCID replies for each
 * advertised operation. Raw frames use receive/transmit; firmware never
 * interprets a PIN or asserts successful verification. Flags=0 is legacy. */
WeaveUsbResult weave_usb_acquire_config(void* owner, WeaveUsbMode mode,
    const uint8_t* hid_report_descriptor, size_t hid_descriptor_size,
    uint8_t report_size, uint8_t pin_support);

/* Acquire exclusive device mode. The owner must be a stable, non-NULL pointer.
 * While active, normal USB CDC/RPC will temporarily disconnect. If the USB
 * interface is locked by the active RPC service, returns WeaveUsbBusy.
 * The existing USB mode is restored on weave_usb_release(). */
WeaveUsbResult weave_usb_acquire(void* owner, WeaveUsbMode mode);
WeaveUsbResult weave_usb_release(void* owner);
/* Channel frames are buffered in the firmware, never in a callback into a FAP.
 * Pass a buffer of 64 bytes for HID or 271 bytes for CCID; the actual frame
 * length is returned in *size. HID reports can be shorter for custom HID.
 * CDC requires a buffer of at least 64 bytes; zero-length USB packets are
 * consumed internally. CDC is a byte stream, not a message-framed protocol.
 * Poll from the FAP worker; returns NoData when there is nothing to read. */
WeaveUsbResult weave_usb_receive(
    void* owner, WeaveUsbChannel channel, uint8_t* buffer, size_t capacity, size_t* size);
/* Nonblocking. Busy indicates another frame still being transmitted.
 * CDC accepts 1..64 bytes per call; split larger streams, retry Busy.
 * CDC Connected requires USB configuration and host DTR (serial port open). */
WeaveUsbResult weave_usb_transmit(
    void* owner, WeaveUsbChannel channel, const uint8_t* buffer, size_t size);
/* Notify the host that the emulated CCID slot is present/absent.
 * The FAP remains responsible for CCID SlotStatus, PowerOn/ATR, APDU and
 * protocol negotiation; this function only emits NotifySlotChange. */
WeaveUsbResult weave_usb_ccid_notify(void* owner, bool present);
/* USB host configured and port active. Independent of Bluetooth connectivity. */
bool weave_usb_connected(void* owner);
/* True only when a CDC USB mode is active and no Weave USB lease exists. */
bool weave_usb_cdc_available(void);

#ifdef __cplusplus
}
#endif
