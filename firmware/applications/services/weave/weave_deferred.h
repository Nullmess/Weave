#pragma once
#include "weave_hardware_policy.h"
/* FAP isolée, une requête en attente, owner supprime la task avant end, callbacks synchrones */
bool weave_deferred_begin(void);
void weave_deferred_end(void);
bool weave_deferred_svc(uint32_t operation, const uint8_t* input, uint8_t* output);
void weave_deferred_service(bool (*network_status)(uint32_t*));
bool weave_deferred_network_status(uint32_t* status);

/* ABI fixe, pas de pointeurs app, HTTP kind = index méthode, id = port ou session */
typedef struct {
    uint8_t action, kind;
    uint16_t id, body_size, reserved;
    char target[128];
    uint8_t body[120];
} WeaveDeferredNetRequest;
/* size = longueur réponse complète, body = page 48 octets */
typedef struct {
    uint32_t state, status, code, size;
    uint8_t body[48];
} WeaveDeferredNetReply;
_Static_assert(sizeof(WeaveDeferredNetRequest)==WEAVE_MPU_NET_REQUEST_SIZE,"network request ABI");
_Static_assert(sizeof(WeaveDeferredNetReply)==WEAVE_MPU_NET_REPLY_SIZE,"network reply ABI");
enum {WeaveDeferredNetOpen, WeaveDeferredNetSend, WeaveDeferredNetReceive, WeaveDeferredNetClose};
/* start renvoie WeaveStatus (0 = en file), release détache et draine */
void weave_deferred_network_service(uint32_t (*start)(uint32_t,const WeaveDeferredNetRequest*), bool (*release)(void));
void weave_deferred_network_reply(uint32_t status,uint32_t code,const uint8_t* data,size_t size,uint32_t offset,uint32_t total,bool more);
bool weave_deferred_network_finish(bool (*release)(void));
/* Adapter production, appelé seulement par coordinateur privilégié */
bool weave_deferred_network_prepare(uint32_t capabilities);
uint32_t weave_deferred_network_start(uint32_t operation,const WeaveDeferredNetRequest* request);
bool weave_deferred_network_release(void);

/* Mailbox service local, submit/poll/cancel, pas de pointeurs ni handles dans l'ABI */
#define WEAVE_LOCAL_MAX_INPUT 2304U
#define WEAVE_LOCAL_MAX_OUTPUT 2080U
#define WEAVE_LOCAL_STAGING 8U
#define WEAVE_LOCAL_CALL(group,kind) (WEAVE_MPU_CALL_LOCAL_FIRST+3U*(uint32_t)(group)+(uint32_t)(kind))
typedef enum {WeaveLocalCrypto, WeaveLocalVault, WeaveLocalKeystore, WeaveLocalUsb, WeaveLocalBle, WeaveLocalNfc} WeaveLocalGroup;
enum {WeaveLocalSubmit, WeaveLocalPoll, WeaveLocalCancel};
enum {WeaveLocalBegin, WeaveLocalWrite, WeaveLocalCommit};
typedef struct {uint32_t action, operation, offset, size; uint8_t body[240];} WeaveLocalCommand;
typedef struct {uint32_t state, status, size, reserved; uint8_t body[48];} WeaveLocalReply;
/* Payload header puis a,b,c,d en little-endian, détails par groupe, valider via adapter */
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
/* 0 succès, autres codes = résultat natif +1 ou erreurs locales */
#define WEAVE_LOCAL_INVALID UINT32_C(0x10000)
#define WEAVE_LOCAL_FAILED UINT32_C(0x10001)
#define WEAVE_LOCAL_DENIED UINT32_C(0x10002)
#define WEAVE_LOCAL_CANCELLED UINT32_C(0x10003)
/* Hooks coordinateur à durée de vie statique */
typedef struct { bool (*is_owner)(void); bool (*continue_run)(void); } WeaveDeferredCryptoHooks;
void weave_deferred_crypto_hooks(const WeaveDeferredCryptoHooks* hooks);
/* WeaveSecurityQuotaExceeded natif + 1, groupes Vault et Keystore */
#define WEAVE_LOCAL_STORAGE_QUOTA_EXCEEDED UINT32_C(9)
void weave_deferred_local_service(uint32_t (*execute)(uint32_t,uint32_t,const uint8_t*,size_t,uint8_t*,size_t*));
bool weave_deferred_local_prepare(uint32_t capabilities);
uint32_t weave_deferred_local_execute(uint32_t group,uint32_t operation,const uint8_t* input,size_t size,uint8_t* output,size_t* out_size);
bool weave_deferred_local_finish(void);
