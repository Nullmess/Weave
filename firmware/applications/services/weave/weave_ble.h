/** Generic peripheral-mode GATT server. One lease, one service, up to four
 * characteristics. UUIDs use BLE little-endian wire order. No FAP callbacks
 * run on the radio thread. Pairing requires MITM authentication; no bonding.
 * Acquisition interrupts the default BLE RPC profile until release. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
#define WEAVE_BLE_API_VERSION 3U
#define WEAVE_BLE_CHAR_MAX 4U
/* Conservative single ATT packet; no long/prepared writes. */
#define WEAVE_BLE_PACKET_MAX 20U
#define WEAVE_BLE_READ 1U
#define WEAVE_BLE_WRITE 2U
#define WEAVE_BLE_NOTIFY 4U
#define WEAVE_BLE_WRITE_COMMAND 8U
#define WEAVE_BLE_INDICATE 16U
typedef struct { uint8_t size; uint8_t bytes[16]; } WeaveBleUuid;
typedef struct { WeaveBleUuid uuid; uint8_t properties; uint8_t max_size; } WeaveBleCharacteristic;
typedef struct {
    WeaveBleUuid service;
    uint8_t count;
    WeaveBleCharacteristic characteristics[WEAVE_BLE_CHAR_MAX];
} WeaveBleConfig;
typedef enum {
    WeaveBleOk, WeaveBleInvalid, WeaveBleDenied, WeaveBleBusy,
    WeaveBleNotOwner, WeaveBleDisconnected, WeaveBleNoData,
    WeaveBleOverflow, WeaveBleUnavailable,
} WeaveBleResult;
typedef struct { uint32_t connection; bool connected; } WeaveBleState;
/* Public initial characteristic values, installed before advertising. One entry
 * per characteristic; size=0 means no initialization. No secrets or session
 * authorization may be stored in the controller database. */
typedef struct { uint8_t size; uint8_t data[WEAVE_BLE_PACKET_MAX]; } WeaveBleInitialValue;
WeaveBleResult weave_ble_acquire(void* owner, const WeaveBleConfig* config);
WeaveBleResult weave_ble_acquire_ex(void* owner, const WeaveBleConfig* config,
    const WeaveBleInitialValue* values, size_t count);
WeaveBleResult weave_ble_release(void* owner);
WeaveBleResult weave_ble_state(void* owner, WeaveBleState* state);
/* Returns OVERFLOW once after dropping the queue. Treat that connection as
 * protocol-invalid; reset application state. No truncated packets returned. */
WeaveBleResult weave_ble_receive(void* owner, uint32_t connection, uint8_t* characteristic,
    uint8_t* data, size_t capacity, size_t* size);
/* READ may be combined with WRITE/WRITE_COMMAND for public negotiation metadata.
 * Controller values persist across connections; never store secrets or authorization state here.
 * For readable values connection=0 is allowed while disconnected. For a
 * connected peer supply its current generation. A successful update is not
 * an indication acknowledgement. An outstanding indication returns Busy on subsequent
 * indication updates until the controller confirms it or the connection ends. */
WeaveBleResult weave_ble_update(void* owner, uint32_t connection, uint8_t characteristic,
    const uint8_t* data, size_t size);
#ifdef __cplusplus
}
#endif
