#pragma once
#include "weave_hardware_policy.h"
/* Single isolated FAP, single outstanding request. begin/end/service run only
 * on the privileged owner task; SVC is the only producer/poller. The owner
 * must delete the isolated task before end. No user pointers are retained.
 * Service callbacks must finish synchronously, with a bounded deadline. */
bool weave_deferred_begin(void);
void weave_deferred_end(void);
bool weave_deferred_svc(uint32_t operation, const uint8_t* input, uint8_t* output);
void weave_deferred_service(bool (*network_status)(uint32_t*));
bool weave_deferred_network_status(uint32_t* status);

/* Wire ABI: fixed-size, no application pointers. HTTP kind is a method index
 * (GET, HEAD, POST, PUT, PATCH, DELETE). Socket kind is TCP/UDP/WS;
 * action is OPEN/SEND/RECV/CLOSE. id is a port on OPEN or session otherwise. */
typedef struct {
    uint8_t action, kind;
    uint16_t id, body_size, reserved;
    char target[128];
    uint8_t body[120];
} WeaveDeferredNetRequest;
/* size is the complete response length; body contains the selected 48-byte page. */
typedef struct {
    uint32_t state, status, code, size;
    uint8_t body[48];
} WeaveDeferredNetReply;
_Static_assert(sizeof(WeaveDeferredNetRequest)==WEAVE_MPU_NET_REQUEST_SIZE,"network request ABI");
_Static_assert(sizeof(WeaveDeferredNetReply)==WEAVE_MPU_NET_REPLY_SIZE,"network reply ABI");
enum {WeaveDeferredNetOpen, WeaveDeferredNetSend, WeaveDeferredNetReceive, WeaveDeferredNetClose};
/* start returns a WeaveStatus (0 means queued); release detaches every
 * request and socket for this execution, and drains outstanding callbacks. */
void weave_deferred_network_service(uint32_t (*start)(uint32_t,const WeaveDeferredNetRequest*), bool (*release)(void));
void weave_deferred_network_reply(uint32_t status,uint32_t code,const uint8_t* data,size_t size,uint32_t offset,uint32_t total,bool more);
bool weave_deferred_network_finish(bool (*release)(void));
/* Production adapter, called only on the privileged FAP coordinator. */
bool weave_deferred_network_prepare(uint32_t capabilities);
uint32_t weave_deferred_network_start(uint32_t operation,const WeaveDeferredNetRequest* request);
bool weave_deferred_network_release(void);

/* Local service mailbox. Calls are group-specific: submit/poll/cancel. All
 * lengths and offsets are bytes; no pointers or native handles cross the ABI.
 * Begin -> contiguous Write chunks -> Commit -> Poll. Crypto cancellation
 * is cooperative; poll reports PENDING until cleanup completes, then
 * FAILED/CANCELLED. A durable storage commit cannot be cancelled once begun.
 * Results are nondestructively paged. */
#define WEAVE_LOCAL_MAX_INPUT 2304U
#define WEAVE_LOCAL_MAX_OUTPUT 2080U
#define WEAVE_LOCAL_STAGING 8U
#define WEAVE_LOCAL_CALL(group,kind) (WEAVE_MPU_CALL_LOCAL_FIRST+3U*(uint32_t)(group)+(uint32_t)(kind))
typedef enum {WeaveLocalCrypto, WeaveLocalVault, WeaveLocalKeystore, WeaveLocalUsb, WeaveLocalBle, WeaveLocalNfc} WeaveLocalGroup;
enum {WeaveLocalSubmit, WeaveLocalPoll, WeaveLocalCancel};
enum {WeaveLocalBegin, WeaveLocalWrite, WeaveLocalCommit};
typedef struct {uint32_t action, operation, offset, size; uint8_t body[240];} WeaveLocalCommand;
typedef struct {uint32_t state, status, size, reserved; uint8_t body[48];} WeaveLocalReply;
/* Payload header followed by a,b,c,d, exactly in that order. All little-endian.
 * Crypto: Random arg=length; AES arg=encrypt, a=key,b=IV/nonce,c=data or AAD,
 * d=GCM data (decrypt appends tag); PBKDF2 arg=rounds,flags=output length,
 * a=password,b=salt. EC arg=curve; RSA generate arg=bits, sign/verify
 * arg=digest, flags=PSS; asymmetric a=key,b=hash/message or OAEP label,
 * c=signature or OAEP data (EC derive uses b=peer key). Generate replies
 * contain private key followed by public key; verify replies have no payload.
 * Vault/keystore: a=namespace,b=name,c=password,d=value/message/peer/ciphertext;
 * keystore arg=algorithm, flags for sign: bit 0 PSS, bits 8..10 digest.
 * USB: arg=mode/channel/present, flags=(pin support<<8)|report size for
 * acquire; a=descriptor or data. CDC mode=4, channel=2, acquire flags=0
 * and no descriptor; send 1..64 bytes, receive up to 64 bytes; no CCID notify.
 * BLE acquire a=WeaveBleConfig bytes and
 * b=optional initial values; arg=connection,flags=characteristic for update.
 * BLE state reply LE32 connection + connected byte; receive characteristic
 * byte + payload. NFC arg=request ID for respond, a=payload; receive reply
 * LE32 id, max response, session generation, active, then APDU bytes.
 * Consult the adapter for exact operation-specific validation. */
typedef struct {uint32_t arg, flags; uint16_t a,b,c,d;} WeaveLocalArgs;
_Static_assert(sizeof(WeaveLocalCommand)==256,"local command ABI");
_Static_assert(sizeof(WeaveLocalReply)==64,"local reply ABI");
_Static_assert(sizeof(WeaveLocalArgs)==16,"local arguments ABI");
enum {WeaveCryptoRandom=1, WeaveCryptoAesCbc, WeaveCryptoAead, WeaveCryptoPbkdf2,
    WeaveCryptoEcGenerate, WeaveCryptoEcPublic, WeaveCryptoEcSign, WeaveCryptoEcVerify, WeaveCryptoEcDerive,
    WeaveCryptoRsaGenerate, WeaveCryptoRsaPublic, WeaveCryptoRsaSign, WeaveCryptoRsaVerify,
    WeaveCryptoRsaOaepEncrypt, WeaveCryptoRsaOaepDecrypt,
    WeaveCryptoEdGenerate, WeaveCryptoEdPublic, WeaveCryptoEdSign, WeaveCryptoEdVerify};
enum {WeaveVaultStore=1, WeaveVaultLoad, WeaveVaultDelete};
enum {WeaveKeyGenerate=1, WeaveKeyPublic, WeaveKeySign, WeaveKeyDerive, WeaveKeyDelete, WeaveKeyDecrypt};
enum {WeaveUsbAcquire=1, WeaveUsbRelease, WeaveUsbReceive, WeaveUsbTransmit, WeaveUsbConnected, WeaveUsbNotify};
enum {WeaveBleAcquire=1, WeaveBleRelease, WeaveBleGetState, WeaveBleReceive, WeaveBleUpdate};
enum {WeaveNfcAcquire=1, WeaveNfcRelease, WeaveNfcState, WeaveNfcReceive, WeaveNfcRespond};
/* 0 success; other codes are native group-specific result+1, or local errors. */
#define WEAVE_LOCAL_INVALID UINT32_C(0x10000)
#define WEAVE_LOCAL_FAILED UINT32_C(0x10001)
#define WEAVE_LOCAL_DENIED UINT32_C(0x10002)
#define WEAVE_LOCAL_CANCELLED UINT32_C(0x10003)
/* Coordinator hooks must have static lifetime. */
typedef struct { bool (*is_owner)(void); bool (*continue_run)(void); } WeaveDeferredCryptoHooks;
void weave_deferred_crypto_hooks(const WeaveDeferredCryptoHooks* hooks);
/* Native WeaveSecurityQuotaExceeded + 1, for Vault and Keystore groups. */
#define WEAVE_LOCAL_STORAGE_QUOTA_EXCEEDED UINT32_C(9)
void weave_deferred_local_service(uint32_t (*execute)(uint32_t,uint32_t,const uint8_t*,size_t,uint8_t*,size_t*));
bool weave_deferred_local_prepare(uint32_t capabilities);
uint32_t weave_deferred_local_execute(uint32_t group,uint32_t operation,const uint8_t* input,size_t size,uint8_t* output,size_t* out_size);
bool weave_deferred_local_finish(void);
