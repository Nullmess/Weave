/* Privileged coordinator only. The SVC path copies messages but never calls
 * these blocking APIs. Native authorization and ownership remain in force. */
#ifdef WEAVE_RESTRICTED_FAP
#include "weave_deferred.h"
#include "weave_security.h"
#include "weave_keystore.h"
#include "weave_permissions.h"
#include "weave_usb.h"
#include "weave_ble.h"
#include "weave_nfc.h"
#include <string.h>

static uint8_t usb_owner, ble_owner, nfc_owner;
static bool usb_active, ble_active, nfc_active;
static const WeavePermission permissions[]={WeavePermissionCount,WeavePermissionVault,
    WeavePermissionKeystore,WeavePermissionUsb,WeavePermissionBle,WeavePermissionNfc};
_Static_assert(WeaveSecurityQuotaExceeded + 1U == WEAVE_LOCAL_STORAGE_QUOTA_EXCEEDED,
    "vault quota status ABI");
static uint32_t native_status(unsigned n) { return n?n+1U:0U; }
bool weave_deferred_local_prepare(uint32_t caps) {
    if(usb_active || ble_active || nfc_active) return false;
    for(unsigned i=1;i<WEAVE_MPU_LOCAL_GROUPS;++i)
        if((caps & (UINT32_C(1)<<(6U+i))) && !weave_permission_check(permissions[i])) return false;
    return true;
}
bool weave_deferred_local_finish(void) {
    if(usb_active && weave_usb_release(&usb_owner)==WeaveUsbOk) usb_active=false;
    if(ble_active && weave_ble_release(&ble_owner)==WeaveBleOk) ble_active=false;
    if(nfc_active && weave_nfc_release(&nfc_owner)==WeaveNfcOk) nfc_active=false;
    return !usb_active && !ble_active && !nfc_active;
}
/* Every slice is validated against the exact wire length before use. */
typedef struct { WeaveLocalArgs h; const uint8_t *a,*b,*c,*d; } Args;
static bool decode(Args* x,const uint8_t* in,size_t n) {
    if(!in || n<sizeof(x->h)) return false;
    memcpy(&x->h,in,sizeof(x->h));
    if((size_t)x->h.a+x->h.b+x->h.c+x->h.d!=n-sizeof(x->h)) return false;
    x->a=in+sizeof(x->h); x->b=x->a+x->h.a; x->c=x->b+x->h.b; x->d=x->c+x->h.c;
    return true;
}
static bool label(char dst[49],const uint8_t* src,size_t n) {
    if(!n || n>48 || memchr(src,0,n)) return false;
    memcpy(dst,src,n); dst[n]=0; return true;
}
static void put32(uint8_t* p,uint32_t n) { for(unsigned i=0;i<4;++i) p[i]=(uint8_t)(n>>(8U*i)); }
static uint32_t crypto(uint32_t op,const Args* x,uint8_t* o,size_t* n) {
    const WeaveLocalArgs h=x->h;
    const uint8_t *a=x->a,*b=x->b,*c=x->c,*d=x->d;
    size_t z=0; bool ok=false;
    const size_t ec=h.arg==WeaveCurveP384?48U:(h.arg==WeaveCurveP256||h.arg==WeaveCurveX25519?32U:0U);
    const size_t pub=h.arg==WeaveCurveX25519?32U:2U*ec+1U;
    switch(op) {
    case WeaveCryptoRandom:
        if(h.a||h.b||h.c||h.d||h.flags||!h.arg||h.arg>*n) return WEAVE_LOCAL_INVALID;
        z=h.arg; ok=weave_security_random(o,z); break;
    case WeaveCryptoAesCbc: /* arg=0 decrypt/1 encrypt; a=key,b=IV,c=data */
        if(h.arg>1||h.flags||h.b!=16||h.d||!h.c||h.c>*n) return WEAVE_LOCAL_INVALID;
        z=h.c; ok=weave_security_aes_cbc(h.arg,a,h.a,b,c,h.c,o,z); break;
    case WeaveCryptoAead: /* a=key,b=nonce,c=AAD,d=data[||tag] */
        if(h.arg>1||h.flags||h.a!=32||h.b!=12) return WEAVE_LOCAL_INVALID;
        if(h.arg) { z=(size_t)h.d+16; if(z>*n) return WEAVE_LOCAL_INVALID;
            ok=weave_security_aead_encrypt(a,b,c,h.c,d,h.d,o,o+h.d); }
        else { if(h.d<16) return WEAVE_LOCAL_INVALID; z=h.d-16; if(z>*n) return WEAVE_LOCAL_INVALID;
            ok=weave_security_aead_decrypt(a,b,c,h.c,d,z,d+z,o); } break;
    case WeaveCryptoPbkdf2: /* arg=iterations, flags=output size */
        if(h.arg<10000||h.arg>150000||!h.flags||h.flags>64||h.c||h.d) return WEAVE_LOCAL_INVALID;
        z=h.flags; ok=weave_security_pbkdf2_sha256(a,h.a,b,h.b,h.arg,o,z); break;
    case WeaveCryptoEcGenerate:
        if(!ec||h.a||h.b||h.c||h.d||h.flags) return WEAVE_LOCAL_INVALID;
        z=ec+pub; ok=weave_security_ec_generate(h.arg,o,ec,o+ec,pub); break;
    case WeaveCryptoEcPublic:
        if(!ec||h.a!=ec||h.b||h.c||h.d||h.flags) return WEAVE_LOCAL_INVALID;
        z=pub; ok=weave_security_ec_public(h.arg,a,h.a,o,z); break;
    case WeaveCryptoEcSign:
        if(!ec||h.a!=ec||h.c||h.d||h.flags) return WEAVE_LOCAL_INVALID;
        z=2*ec; ok=weave_security_ecdsa_sign(h.arg,a,h.a,b,h.b,o,z); break;
    case WeaveCryptoEcVerify:
        if(!ec||h.a!=pub||h.c!=2*ec||h.d||h.flags) return WEAVE_LOCAL_INVALID;
        ok=weave_security_ecdsa_verify(h.arg,a,h.a,b,h.b,c,h.c); break;
    case WeaveCryptoEcDerive:
        if(!ec||h.a!=ec||h.b!=pub||h.c||h.d||h.flags) return WEAVE_LOCAL_INVALID;
        z=ec; ok=weave_security_ecdh(h.arg,a,h.a,b,h.b,o,z); break;
    case WeaveCryptoRsaGenerate:
        if((h.arg!=2048&&h.arg!=3072)||h.a||h.b||h.c||h.d||h.flags) return WEAVE_LOCAL_INVALID;
        z=h.arg/4U; ok=weave_security_rsa_generate(h.arg,o,z/2,o+z/2,z/2); break;
    case WeaveCryptoRsaPublic:
        if(h.arg||h.flags||h.b||h.c||h.d||(h.a!=256&&h.a!=384)) return WEAVE_LOCAL_INVALID;
        z=h.a; ok=weave_security_rsa_public(a,h.a,o,z); break;
    case WeaveCryptoRsaSign:
        if(h.flags>1||h.c||h.d||(h.a!=256&&h.a!=384)) return WEAVE_LOCAL_INVALID;
        z=h.a; ok=weave_security_rsa_sign(h.flags,h.arg,a,h.a,b,h.b,o,z); break;
    case WeaveCryptoRsaVerify:
        if(h.flags>1||h.d||(h.a!=256&&h.a!=384)||h.c!=h.a) return WEAVE_LOCAL_INVALID;
        ok=weave_security_rsa_verify(h.flags,h.arg,a,h.a,b,h.b,c,h.c); break;
    case WeaveCryptoRsaOaepEncrypt:
        if(h.arg||h.flags||h.d||(h.a!=256&&h.a!=384)) return WEAVE_LOCAL_INVALID;
        z=h.a; ok=weave_security_rsa_oaep_encrypt(a,h.a,b,h.b,c,h.c,o,z); break;
    case WeaveCryptoRsaOaepDecrypt:
        if(h.arg||h.flags||h.d||(h.a!=256&&h.a!=384)||h.c!=h.a) return WEAVE_LOCAL_INVALID;
        ok=weave_security_rsa_oaep_decrypt(a,h.a,b,h.b,c,h.c,o,*n,&z); break;
    case WeaveCryptoEdGenerate:
        if(h.arg||h.flags||h.a||h.b||h.c||h.d) return WEAVE_LOCAL_INVALID;
        z=64; ok=weave_security_ed25519_generate(o,32,o+32,32); break;
    case WeaveCryptoEdPublic:
        if(h.arg||h.flags||h.a!=32||h.b||h.c||h.d) return WEAVE_LOCAL_INVALID;
        z=32; ok=weave_security_ed25519_public(a,h.a,o,z); break;
    case WeaveCryptoEdSign:
        if(h.arg||h.flags||h.a!=32||h.c||h.d) return WEAVE_LOCAL_INVALID;
        z=64; ok=weave_security_ed25519_sign(a,h.a,b,h.b,o,z); break;
    case WeaveCryptoEdVerify:
        if(h.arg||h.flags||h.a!=32||h.c!=64||h.d) return WEAVE_LOCAL_INVALID;
        ok=weave_security_ed25519_verify(a,h.a,b,h.b,c,h.c); break;
    default: return WEAVE_LOCAL_INVALID;
    }
    *n=ok?z:0; return ok?0:WEAVE_LOCAL_FAILED;
}
static size_t key_width(uint32_t alg) {
    switch(alg) {
    case WeaveKeyP256Sign: case WeaveKeyP256Derive: return 65;
    case WeaveKeyP384Sign: case WeaveKeyP384Derive: return 97;
    case WeaveKeyEd25519: case WeaveKeyX25519: return 32;
    case WeaveKeyRsa2048Sign: case WeaveKeyRsa2048Oaep: return 256;
    case WeaveKeyRsa3072Sign: case WeaveKeyRsa3072Oaep: return 384;
    default: return 0;
    }
}
static uint32_t storage(uint32_t group,uint32_t op,const Args* x,uint8_t* o,size_t* n) {
    char ns[49],name[49]; const WeaveLocalArgs h=x->h;
    if(!label(ns,x->a,h.a)||!label(name,x->b,h.b)||h.c>128) return WEAVE_LOCAL_INVALID;
    WeaveSecurityResult result=WeaveSecurityInvalid; size_t z=0;
    if(group==WeaveLocalVault) {
        if(h.arg||h.flags) return WEAVE_LOCAL_INVALID;
        if(op==WeaveVaultStore && h.c && h.d<=WEAVE_SECRET_MAX_SIZE)
            result=weave_secret_store(ns,name,x->c,h.c,x->d,h.d);
        else if(op==WeaveVaultLoad && h.c && !h.d)
            result=weave_secret_load(ns,name,x->c,h.c,o,WEAVE_SECRET_MAX_SIZE,&z);
        else if(op==WeaveVaultDelete && !h.c && !h.d) result=weave_secret_delete(ns,name);
    } else {
        const size_t width=key_width(h.arg);
        if(op==WeaveKeyDelete && !h.arg && !h.flags && !h.c && !h.d) result=weave_keystore_delete(ns,name);
        else if(width && h.c) {
            if(op==WeaveKeyGenerate && !h.flags && !h.d) { z=width; result=weave_keystore_generate(ns,name,h.arg,x->c,h.c,o,z); }
            else if(op==WeaveKeyPublic && !h.flags && !h.d) { z=width; result=weave_keystore_public(ns,name,h.arg,x->c,h.c,o,z); }
            else if(op==WeaveKeySign && !(h.flags & ~UINT32_C(0x701))) {
                z=h.arg==WeaveKeyP256Sign||h.arg==WeaveKeyEd25519?64:h.arg==WeaveKeyP384Sign?96:width;
                result=weave_keystore_sign(ns,name,h.arg,x->c,h.c,h.flags&1U,h.flags>>8,x->d,h.d,o,z);
            } else if(op==WeaveKeyDerive && !h.flags) {
                z=h.arg==WeaveKeyP384Derive?48:32;
                result=weave_keystore_derive(ns,name,h.arg,x->c,h.c,x->d,h.d,o,z);
            } else if(op==WeaveKeyDecrypt && !h.flags)
                result=weave_keystore_decrypt_oaep(ns,name,h.arg,x->c,h.c,NULL,0,x->d,h.d,o,*n,&z);
        }
    }
    *n=result==WeaveSecurityOk?z:0; return native_status(result);
}
static uint32_t usb(uint32_t op,const Args* x,uint8_t* o,size_t* n) {
    const WeaveLocalArgs h=x->h; size_t z=0; WeaveUsbResult r=WeaveUsbInvalid;
    if(h.b||h.c||h.d) return WEAVE_LOCAL_INVALID;
    if(op==WeaveUsbAcquire) {
        if(usb_active||h.arg<WeaveUsbModeHid||h.arg>WeaveUsbModeCdc||h.flags>0xffffU) return WEAVE_LOCAL_INVALID;
        if(h.arg==WeaveUsbModeCdc && (h.a||h.flags)) return WEAVE_LOCAL_INVALID;
        if(h.a || h.flags) r=weave_usb_acquire_config(&usb_owner,h.arg,h.a?x->a:NULL,h.a,h.flags&255U,h.flags>>8);
        else r=weave_usb_acquire(&usb_owner,h.arg);
        usb_active=r==WeaveUsbOk;
    } else if(!usb_active) return WEAVE_LOCAL_DENIED;
    else if(op==WeaveUsbRelease && !h.a && !h.arg && !h.flags) {r=weave_usb_release(&usb_owner); if(r==WeaveUsbOk) usb_active=false;}
    else if(op==WeaveUsbReceive && !h.a && h.arg<=WeaveUsbChannelCdc && !h.flags) r=weave_usb_receive(&usb_owner,h.arg,o,*n,&z);
    else if(op==WeaveUsbTransmit && h.arg<=WeaveUsbChannelCdc && !h.flags) r=weave_usb_transmit(&usb_owner,h.arg,x->a,h.a);
    else if(op==WeaveUsbConnected && !h.a && !h.arg && !h.flags) {o[0]=weave_usb_connected(&usb_owner);z=1;r=WeaveUsbOk;}
    else if(op==WeaveUsbNotify && !h.a && h.arg<=1 && !h.flags) r=weave_usb_ccid_notify(&usb_owner,h.arg);
    *n=r==WeaveUsbOk?z:0;return native_status(r);
}
static uint32_t ble(uint32_t op,const Args* x,uint8_t* o,size_t* n) {
    const WeaveLocalArgs h=x->h; size_t z=0; WeaveBleResult r=WeaveBleInvalid;
    if(h.c||h.d) return WEAVE_LOCAL_INVALID;
    if(op==WeaveBleAcquire) {
        if(ble_active||h.arg||h.flags||h.a!=sizeof(WeaveBleConfig)) return WEAVE_LOCAL_INVALID;
        WeaveBleConfig cfg; memcpy(&cfg,x->a,sizeof(cfg));
        if(!cfg.count||cfg.count>WEAVE_BLE_CHAR_MAX) return WEAVE_LOCAL_INVALID;
        if(h.b) {
            WeaveBleInitialValue values[WEAVE_BLE_CHAR_MAX];
            if(h.b!=cfg.count*sizeof(values[0])) return WEAVE_LOCAL_INVALID;
            memcpy(values,x->b,h.b); r=weave_ble_acquire_ex(&ble_owner,&cfg,values,cfg.count);
        } else r=weave_ble_acquire(&ble_owner,&cfg);
        ble_active=r==WeaveBleOk;
    } else if(!ble_active) return WEAVE_LOCAL_DENIED;
    else if(op==WeaveBleRelease && !h.a && !h.b && !h.arg && !h.flags) {r=weave_ble_release(&ble_owner);if(r==WeaveBleOk)ble_active=false;}
    else if(op==WeaveBleGetState && !h.a && !h.b && !h.arg && !h.flags) {
        WeaveBleState state={0};r=weave_ble_state(&ble_owner,&state);put32(o,state.connection);o[4]=state.connected;z=5;
    } else if(op==WeaveBleReceive && !h.a && !h.b && !h.flags) {
        r=weave_ble_receive(&ble_owner,h.arg,o,o+1,*n-1,&z);z++;
    } else if(op==WeaveBleUpdate && !h.b && h.flags<WEAVE_BLE_CHAR_MAX)
        r=weave_ble_update(&ble_owner,h.arg,h.flags,x->a,h.a);
    *n=r==WeaveBleOk?z:0;return native_status(r);
}
static uint32_t nfc(uint32_t op,const Args* x,uint8_t* o,size_t* n) {
    const WeaveLocalArgs h=x->h; size_t z=0; WeaveNfcResult r=WeaveNfcInvalid;
    if(h.b||h.c||h.d||h.flags) return WEAVE_LOCAL_INVALID;
    if(op==WeaveNfcAcquire && !h.arg && !h.a && !nfc_active) {r=weave_nfc_acquire(&nfc_owner);nfc_active=r==WeaveNfcOk;}
    else if(!nfc_active) return WEAVE_LOCAL_DENIED;
    else if(op==WeaveNfcRelease && !h.arg && !h.a) {r=weave_nfc_release(&nfc_owner);if(r==WeaveNfcOk)nfc_active=false;}
    else if(op==WeaveNfcState && !h.arg && !h.a) {WeaveNfcSession s={0};r=weave_nfc_session(&nfc_owner,&s);put32(o,s.generation);o[4]=s.active;z=5;}
    else if(op==WeaveNfcReceive && !h.arg && !h.a) {
        WeaveNfcSession s={0};WeaveNfcRequest req={0};
        r=weave_nfc_receive_ex(&nfc_owner,&req,&s,o+16,*n-16);
        if(r==WeaveNfcOk){put32(o,req.id);put32(o+4,req.response_max);put32(o+8,s.generation);put32(o+12,s.active);z=16+req.size;}
    } else if(op==WeaveNfcRespond) r=weave_nfc_respond(&nfc_owner,h.arg,x->a,h.a);
    *n=r==WeaveNfcOk?z:0;return native_status(r);
}
uint32_t weave_deferred_local_execute(uint32_t group,uint32_t operation,const uint8_t* input,size_t size,uint8_t* output,size_t* out_size) {
    Args x;
    if(group>=WEAVE_MPU_LOCAL_GROUPS || !output || !out_size || *out_size<WEAVE_LOCAL_MAX_OUTPUT || !decode(&x,input,size)) return WEAVE_LOCAL_INVALID;
    if(group && !weave_permission_has(permissions[group])) return WEAVE_LOCAL_DENIED;
    switch(group) {
    case WeaveLocalCrypto: return crypto(operation,&x,output,out_size);
    case WeaveLocalVault: case WeaveLocalKeystore: return storage(group,operation,&x,output,out_size);
    case WeaveLocalUsb: return usb(operation,&x,output,out_size);
    case WeaveLocalBle: return ble(operation,&x,output,out_size);
    case WeaveLocalNfc: return nfc(operation,&x,output,out_size);
    default: return WEAVE_LOCAL_INVALID;
    }
}
#endif
