#include "weave_deferred.h"
#include "weave_crypto_cancel.h"
#include <mbedtls/bignum.h>
#include "weave_security.h"
#include "weave_keystore.h"
#include "weave_permissions.h"
#include "weave_usb.h"
#include "weave_ble.h"
#include "weave_nfc.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned grants=0xff, checked;
static void *usb_token,*ble_token,*nfc_token;
static unsigned release_count;
static WeaveUsbMode test_usb_mode;
bool weave_permission_check(WeavePermission c){checked|=1U<<c;return weave_permission_has(c);}
bool weave_permission_has(WeavePermission c){return (grants&(1U<<c))!=0;}
static uint8_t stored[2048];static size_t stored_size;static bool quota_full;
WeaveSecurityResult weave_secret_store(const char* ns,const char* name,const uint8_t* pw,size_t p,const uint8_t* v,size_t n){assert(!strcmp(ns,"ns")&&!strcmp(name,"name")&&p==2&&!memcmp(pw,"pw",2)&&n<=sizeof(stored));if(quota_full)return WeaveSecurityQuotaExceeded;memcpy(stored,v,n);stored_size=n;return WeaveSecurityOk;}
WeaveSecurityResult weave_secret_load(const char* ns,const char* name,const uint8_t* pw,size_t p,uint8_t* out,size_t cap,size_t* n){assert(!strcmp(ns,"ns")&&!strcmp(name,"name")&&p==2&&!memcmp(pw,"pw",2)&&cap>=stored_size);memcpy(out,stored,stored_size);*n=stored_size;return WeaveSecurityOk;}
WeaveSecurityResult weave_secret_delete(const char* ns,const char* name){assert(!strcmp(ns,"ns")&&!strcmp(name,"name"));stored_size=0;return WeaveSecurityOk;}
WeaveSecurityResult weave_keystore_generate(const char* ns,const char* name,WeaveKeyAlgorithm a,const uint8_t* p,size_t pn,uint8_t* out,size_t n){assert(!strcmp(ns,"ns")&&!strcmp(name,"name")&&a==WeaveKeyEd25519&&pn==2&&!memcmp(p,"pw",2)&&n==32);if(quota_full)return WeaveSecurityQuotaExceeded;memset(out,0xab,n);return WeaveSecurityOk;}
WeaveSecurityResult weave_keystore_public(const char* ns,const char* name,WeaveKeyAlgorithm a,const uint8_t* p,size_t pn,uint8_t* out,size_t n){return weave_keystore_generate(ns,name,a,p,pn,out,n);}
WeaveSecurityResult weave_keystore_sign(const char* ns,const char* name,WeaveKeyAlgorithm a,const uint8_t* p,size_t pn,bool pss,WeaveDigest d,const uint8_t* in,size_t in_n,uint8_t* out,size_t n){(void)pss;(void)d;(void)in;(void)in_n;assert(n==64);return weave_keystore_generate(ns,name,a,p,pn,out,32);}
WeaveSecurityResult weave_keystore_derive(const char* ns,const char* name,WeaveKeyAlgorithm a,const uint8_t* p,size_t pn,const uint8_t* peer,size_t peer_n,uint8_t* out,size_t n){(void)ns;(void)name;(void)a;(void)p;(void)pn;(void)peer;(void)peer_n;(void)out;(void)n;return WeaveSecurityDenied;}
WeaveSecurityResult weave_keystore_decrypt_oaep(const char* ns,const char* name,WeaveKeyAlgorithm a,const uint8_t* p,size_t pn,const uint8_t* label,size_t ln,const uint8_t* in,size_t in_n,uint8_t* out,size_t cap,size_t* n){(void)ns;(void)name;(void)a;(void)p;(void)pn;(void)label;(void)ln;(void)in;(void)in_n;(void)out;(void)cap;(void)n;return WeaveSecurityDenied;}
WeaveSecurityResult weave_keystore_delete(const char* ns,const char* name){return weave_secret_delete(ns,name);}
WeaveUsbResult weave_usb_acquire(void* owner,WeaveUsbMode m){assert(!usb_token&&owner&&(m==WeaveUsbModeHid||m==WeaveUsbModeCdc));test_usb_mode=m;usb_token=owner;return WeaveUsbOk;}
WeaveUsbResult weave_usb_acquire_config(void* owner,WeaveUsbMode m,const uint8_t* desc,size_t len,uint8_t rs,uint8_t pin){(void)desc;(void)len;(void)rs;(void)pin;return weave_usb_acquire(owner,m);}
WeaveUsbResult weave_usb_release(void* owner){assert(owner==usb_token);usb_token=NULL;release_count++;return WeaveUsbOk;}
WeaveUsbResult weave_usb_receive(void* owner,WeaveUsbChannel c,uint8_t* data,size_t cap,size_t* n){assert(owner==usb_token&&c==(test_usb_mode==WeaveUsbModeCdc?WeaveUsbChannelCdc:WeaveUsbChannelHid)&&cap>=64);memset(data,0x51,64);*n=64;return WeaveUsbOk;}
WeaveUsbResult weave_usb_transmit(void* owner,WeaveUsbChannel c,const uint8_t* data,size_t n){assert(owner==usb_token&&c==(test_usb_mode==WeaveUsbModeCdc?WeaveUsbChannelCdc:WeaveUsbChannelHid)&&n==3&&!memcmp(data,"abc",3));return WeaveUsbOk;}
WeaveUsbResult weave_usb_ccid_notify(void* owner,bool b){assert(owner==usb_token);(void)b;return WeaveUsbOk;}
bool weave_usb_connected(void* owner){return owner==usb_token;}
WeaveBleResult weave_ble_acquire(void* owner,const WeaveBleConfig* cfg){assert(!ble_token&&owner&&cfg->count==1);ble_token=owner;return WeaveBleOk;}
WeaveBleResult weave_ble_acquire_ex(void* owner,const WeaveBleConfig* cfg,const WeaveBleInitialValue* v,size_t n){(void)v;assert(n==cfg->count);return weave_ble_acquire(owner,cfg);}
WeaveBleResult weave_ble_release(void* owner){assert(owner==ble_token);ble_token=NULL;release_count++;return WeaveBleOk;}
WeaveBleResult weave_ble_state(void* owner,WeaveBleState* state){assert(owner==ble_token);*state=(WeaveBleState){42,true};return WeaveBleOk;}
WeaveBleResult weave_ble_receive(void* owner,uint32_t conn,uint8_t* ch,uint8_t* data,size_t cap,size_t* n){assert(owner==ble_token&&conn==42&&cap>=3);*ch=0;memcpy(data,"abc",3);*n=3;return WeaveBleOk;}
WeaveBleResult weave_ble_update(void* owner,uint32_t conn,uint8_t ch,const uint8_t* data,size_t n){assert(owner==ble_token&&conn==42&&ch==0&&n==3&&!memcmp(data,"abc",3));return WeaveBleOk;}
WeaveNfcResult weave_nfc_acquire(void* owner){assert(!nfc_token&&owner);nfc_token=owner;return WeaveNfcOk;}
WeaveNfcResult weave_nfc_release(void* owner){assert(owner==nfc_token);nfc_token=NULL;release_count++;return WeaveNfcOk;}
WeaveNfcResult weave_nfc_session(void* owner,WeaveNfcSession* s){assert(owner==nfc_token);*s=(WeaveNfcSession){27,true};return WeaveNfcOk;}
WeaveNfcResult weave_nfc_receive_ex(void* owner,WeaveNfcRequest* r,WeaveNfcSession* s,uint8_t* data,size_t cap){assert(owner==nfc_token&&cap>=1024);*r=(WeaveNfcRequest){23,1024,1024};*s=(WeaveNfcSession){27,true};memset(data,0x25,1024);return WeaveNfcOk;}
WeaveNfcResult weave_nfc_respond(void* owner,uint32_t id,const uint8_t* data,size_t n){assert(owner==nfc_token&&id==23&&n==3&&!memcmp(data,"abc",3));return WeaveNfcOk;}
static uint8_t input[WEAVE_LOCAL_MAX_INPUT],output[WEAVE_LOCAL_MAX_OUTPUT];
static size_t nout;
static bool submit(unsigned g,WeaveLocalCommand* c){return weave_deferred_svc(WEAVE_LOCAL_CALL(g,WeaveLocalSubmit),(uint8_t*)c,NULL);}
static bool poll(unsigned g,uint32_t offset,WeaveLocalReply* r){return weave_deferred_svc(WEAVE_LOCAL_CALL(g,WeaveLocalPoll),(uint8_t*)&offset,(uint8_t*)r);}
static unsigned execute_count;
static uint32_t observed_native_status;
static uint32_t observe_execute(uint32_t g,uint32_t op,const uint8_t* in,size_t n,uint8_t* out,size_t* on){
    execute_count++;
    observed_native_status=weave_deferred_local_execute(g,op,in,n,out,on);
    return observed_native_status;
}
static void stage(unsigned g,unsigned op,WeaveLocalArgs h,const void* a,const void* b,const void* c,const void* d){
    size_t total=sizeof(h);memcpy(input,&h,total);
    if(h.a){memcpy(input+total,a,h.a);total+=h.a;} if(h.b){memcpy(input+total,b,h.b);total+=h.b;}
    if(h.c){memcpy(input+total,c,h.c);total+=h.c;} if(h.d){memcpy(input+total,d,h.d);total+=h.d;}
    WeaveLocalCommand cmd={.action=WeaveLocalBegin,.operation=op,.size=total};assert(submit(g,&cmd));
    WeaveLocalReply r;assert(poll(g,0,&r)&&r.state==WEAVE_LOCAL_STAGING);
    cmd=(WeaveLocalCommand){.action=WeaveLocalCommit};assert(!submit(g,&cmd));
    for(size_t offset=0;offset<total;){size_t n=total-offset;if(n>sizeof(cmd.body))n=sizeof(cmd.body);
        cmd=(WeaveLocalCommand){.action=WeaveLocalWrite,.offset=offset,.size=n};memcpy(cmd.body,input+offset,n);assert(submit(g,&cmd));offset+=n;}
    cmd=(WeaveLocalCommand){.action=WeaveLocalCommit};assert(submit(g,&cmd));assert(!submit(g,&cmd));
    memset(input,0xcc,sizeof(input));assert(poll(g,0,&r)&&r.state==WEAVE_MPU_DEFER_PENDING);
    assert(!poll((g+1)%WEAVE_MPU_LOCAL_GROUPS,0,&r));
}
static uint32_t request(unsigned g,unsigned op,WeaveLocalArgs h,const void* a,const void* b,const void* c,const void* d){
    stage(g,op,h,a,b,c,d);
    weave_deferred_local_service(observe_execute);
    WeaveLocalReply r;
    assert(poll(g,0,&r)&&(r.state==WEAVE_MPU_DEFER_DONE||r.state==WEAVE_MPU_DEFER_FAILED));
    nout=r.size;uint32_t status=r.status;assert(nout<=sizeof(output));
    memset(output,0,sizeof(output));for(size_t offset=0;offset<nout;offset+=sizeof(r.body)){assert(poll(g,offset,&r));size_t n=nout-offset;if(n>sizeof(r.body))n=sizeof(r.body);memcpy(output+offset,r.body,n);}
    assert(!poll(g,nout+1,&r));return status;
}
static unsigned checkpoints, cancel_at;
static bool test_owner=true, simulate_deadline;
static bool test_is_owner(void){return test_owner;}
static bool test_continue(void){
    checkpoints++;
    if(checkpoints!=cancel_at) return true;
    if(simulate_deadline) return false;
    WeaveLocalReply r;
    assert(!weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalVault,WeaveLocalCancel),NULL,NULL));
    assert(weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalCancel),NULL,NULL));
    assert(weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalCancel),NULL,NULL));
    assert(poll(WeaveLocalCrypto,0,&r)&&r.state==WEAVE_MPU_DEFER_PENDING&&!r.size);
    assert(!submit(WeaveLocalCrypto,&(WeaveLocalCommand){.action=WeaveLocalBegin,.operation=1,.size=16}));
    /* An unrelated firmware task must not inherit the cancellation. */
    test_owner=false;
    assert(weave_deferred_crypto_checkpoint());
    test_owner=true;
    return true;
}
static const WeaveDeferredCryptoHooks test_hooks={test_is_owner,test_continue};
static void cancelled_reply(unsigned g){
    WeaveLocalReply r;
    assert(poll(g,0,&r)&&r.state==WEAVE_MPU_DEFER_FAILED&&r.status==WEAVE_LOCAL_CANCELLED&&!r.size);
    assert(!memcmp(r.body,(uint8_t[48]){0},48));
}
static uint32_t commit_execute(uint32_t g,uint32_t op,const uint8_t* in,size_t n,uint8_t* out,size_t* on){
    (void)g;(void)op;(void)in;(void)n;
    assert(weave_deferred_crypto_commit());
    assert(!weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalKeystore,WeaveLocalCancel),NULL,NULL));
    out[0]=17;*on=1;return 0;
}
static uint32_t mpi_execute(uint32_t g,uint32_t op,const uint8_t* in,size_t n,uint8_t* out,size_t* on){
    (void)g;(void)op;(void)in;(void)n;(void)out;
    mbedtls_mpi a,e,nmod,x;
    mbedtls_mpi_init(&a);mbedtls_mpi_init(&e);mbedtls_mpi_init(&nmod);mbedtls_mpi_init(&x);
    assert(!mbedtls_mpi_lset(&a,2)&&!mbedtls_mpi_lset(&e,1)&&!mbedtls_mpi_shift_l(&e,1023));
    assert(!mbedtls_mpi_lset(&nmod,65537));
    int rc=mbedtls_mpi_exp_mod(&x,&a,&e,&nmod,NULL);
    assert(rc!=0&&mbedtls_mpi_cmp_int(&x,0)==0);
    mbedtls_mpi_free(&a);mbedtls_mpi_free(&e);mbedtls_mpi_free(&nmod);mbedtls_mpi_free(&x);
    *on=0;return WEAVE_LOCAL_FAILED;
}
static void cancel_tests(void){
    WeaveLocalArgs kdf={.arg=150000,.flags=32,.a=8,.b=4};
    unsigned before=execute_count;
    stage(WeaveLocalCrypto,WeaveCryptoPbkdf2,kdf,"password","salt",NULL,NULL);
    assert(weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalCancel),NULL,NULL));
    weave_deferred_local_service(observe_execute);assert(execute_count==before);cancelled_reply(WeaveLocalCrypto);
    weave_deferred_crypto_hooks(&test_hooks);
    checkpoints=0;cancel_at=4;
    assert(request(WeaveLocalCrypto,WeaveCryptoPbkdf2,kdf,"password","salt",NULL,NULL)==WEAVE_LOCAL_CANCELLED);
    assert(observed_native_status==WEAVE_LOCAL_FAILED&&checkpoints==cancel_at&&!nout);cancelled_reply(WeaveLocalCrypto);
    checkpoints=0;cancel_at=4;simulate_deadline=true;
    assert(request(WeaveLocalCrypto,WeaveCryptoPbkdf2,kdf,"password","salt",NULL,NULL)==WEAVE_LOCAL_CANCELLED);
    assert(observed_native_status==WEAVE_LOCAL_FAILED&&checkpoints==cancel_at&&!nout);simulate_deadline=false;
    checkpoints=0;cancel_at=5;
    stage(WeaveLocalCrypto,WeaveCryptoRsaGenerate,(WeaveLocalArgs){.arg=2048},NULL,NULL,NULL,NULL);
    weave_deferred_local_service(mpi_execute);cancelled_reply(WeaveLocalCrypto);
    assert(checkpoints==cancel_at);
    checkpoints=0;cancel_at=6;
    assert(request(WeaveLocalCrypto,WeaveCryptoRsaGenerate,(WeaveLocalArgs){.arg=2048},NULL,NULL,NULL,NULL)==WEAVE_LOCAL_CANCELLED);
    assert(observed_native_status==WEAVE_LOCAL_FAILED&&checkpoints==cancel_at&&!nout);
    checkpoints=0;cancel_at=5;
    assert(request(WeaveLocalCrypto,WeaveCryptoEcGenerate,(WeaveLocalArgs){.arg=WeaveCurveP256},NULL,NULL,NULL,NULL)==WEAVE_LOCAL_CANCELLED);
    assert(observed_native_status==WEAVE_LOCAL_FAILED&&checkpoints==cancel_at&&!nout);
    /* A short atomic primitive can complete before the next checkpoint, but
       its result must never escape when cancellation wins publication. */
    checkpoints=0;cancel_at=2;
    assert(request(WeaveLocalCrypto,WeaveCryptoEdGenerate,(WeaveLocalArgs){0},NULL,NULL,NULL,NULL)==WEAVE_LOCAL_CANCELLED);
    assert(observed_native_status==0&&checkpoints==2&&!nout);
    /* Storage commit is a point of no return. It reports the real outcome. */
    checkpoints=0;cancel_at=0;
    stage(WeaveLocalKeystore,WeaveKeyGenerate,(WeaveLocalArgs){0},NULL,NULL,NULL,NULL);
    weave_deferred_local_service(commit_execute);
    WeaveLocalReply r;assert(poll(WeaveLocalKeystore,0,&r)&&r.state==WEAVE_MPU_DEFER_DONE&&r.size==1&&r.body[0]==17);
    weave_deferred_crypto_hooks(NULL);
    assert(!request(WeaveLocalCrypto,WeaveCryptoRandom,(WeaveLocalArgs){.arg=16},NULL,NULL,NULL,NULL)&&nout==16);
    puts("Crypto cancellation: queued, PBKDF2, RSA/ECC, deadline, unrelated task, late result, durable commit and retry PASS");
}
static void crypto_tests(void){
    uint8_t key[32]={0},nonce[12]={0},iv[16]={0},plain[32]={0},encrypted[48],seed[32],pub[384],priv[384],sig[384],hash[32]={0};
    assert(!request(WeaveLocalCrypto,WeaveCryptoRandom,(WeaveLocalArgs){.arg=16},NULL,NULL,NULL,NULL)&&nout==16);
    assert(!request(WeaveLocalCrypto,WeaveCryptoAesCbc,(WeaveLocalArgs){.arg=1,.a=32,.b=16,.c=32},key,iv,plain,NULL)&&nout==32);memcpy(encrypted,output,32);
    assert(!request(WeaveLocalCrypto,WeaveCryptoAesCbc,(WeaveLocalArgs){.a=32,.b=16,.c=32},key,iv,encrypted,NULL)&&nout==32&&!memcmp(output,plain,32));
    assert(!request(WeaveLocalCrypto,WeaveCryptoAead,(WeaveLocalArgs){.arg=1,.a=32,.b=12,.d=32},key,nonce,NULL,plain)&&nout==48);memcpy(encrypted,output,48);
    assert(!request(WeaveLocalCrypto,WeaveCryptoAead,(WeaveLocalArgs){.a=32,.b=12,.d=48},key,nonce,NULL,encrypted)&&nout==32&&!memcmp(output,plain,32));
    encrypted[47]^=1;assert(request(WeaveLocalCrypto,WeaveCryptoAead,(WeaveLocalArgs){.a=32,.b=12,.d=48},key,nonce,NULL,encrypted)&&!nout);
    uint8_t expected[32];assert(weave_security_pbkdf2_sha256((uint8_t*)"password",8,(uint8_t*)"salt",4,10000,expected,32));
    assert(!request(WeaveLocalCrypto,WeaveCryptoPbkdf2,(WeaveLocalArgs){.arg=10000,.flags=32,.a=8,.b=4},"password","salt",NULL,NULL)&&nout==32&&!memcmp(output,expected,32));
    assert(request(WeaveLocalCrypto,WeaveCryptoPbkdf2,(WeaveLocalArgs){.arg=150001,.flags=32,.a=8,.b=4},"password","salt",NULL,NULL)&&!nout);
    assert(!request(WeaveLocalCrypto,WeaveCryptoEdGenerate,(WeaveLocalArgs){0},NULL,NULL,NULL,NULL)&&nout==64);memcpy(seed,output,32);memcpy(pub,output+32,32);
    assert(!request(WeaveLocalCrypto,WeaveCryptoEdPublic,(WeaveLocalArgs){.a=32},seed,NULL,NULL,NULL)&&nout==32&&!memcmp(output,pub,32));
    assert(!request(WeaveLocalCrypto,WeaveCryptoEdSign,(WeaveLocalArgs){.a=32,.b=3},seed,"abc",NULL,NULL)&&nout==64);memcpy(sig,output,64);
    assert(!request(WeaveLocalCrypto,WeaveCryptoEdVerify,(WeaveLocalArgs){.a=32,.b=3,.c=64},pub,"abc",sig,NULL)&&!nout);
    sig[0]^=1;assert(request(WeaveLocalCrypto,WeaveCryptoEdVerify,(WeaveLocalArgs){.a=32,.b=3,.c=64},pub,"abc",sig,NULL)&&!nout);
    assert(!request(WeaveLocalCrypto,WeaveCryptoEcGenerate,(WeaveLocalArgs){.arg=WeaveCurveP256},NULL,NULL,NULL,NULL)&&nout==97);memcpy(priv,output,32);memcpy(pub,output+32,65);
    assert(!request(WeaveLocalCrypto,WeaveCryptoEcPublic,(WeaveLocalArgs){.arg=WeaveCurveP256,.a=32},priv,NULL,NULL,NULL)&&nout==65&&!memcmp(output,pub,65));
    assert(!request(WeaveLocalCrypto,WeaveCryptoEcSign,(WeaveLocalArgs){.arg=WeaveCurveP256,.a=32,.b=32},priv,hash,NULL,NULL)&&nout==64);memcpy(sig,output,64);
    assert(!request(WeaveLocalCrypto,WeaveCryptoEcVerify,(WeaveLocalArgs){.arg=WeaveCurveP256,.a=65,.b=32,.c=64},pub,hash,sig,NULL)&&!nout);
    assert(!request(WeaveLocalCrypto,WeaveCryptoEcDerive,(WeaveLocalArgs){.arg=WeaveCurveP256,.a=32,.b=65},priv,pub,NULL,NULL)&&nout==32);
    assert(!request(WeaveLocalCrypto,WeaveCryptoRsaGenerate,(WeaveLocalArgs){.arg=2048},NULL,NULL,NULL,NULL)&&nout==512);memcpy(priv,output,256);memcpy(pub,output+256,256);
    assert(!request(WeaveLocalCrypto,WeaveCryptoRsaPublic,(WeaveLocalArgs){.a=256},priv,NULL,NULL,NULL)&&nout==256&&!memcmp(pub,output,256));
    assert(!request(WeaveLocalCrypto,WeaveCryptoRsaSign,(WeaveLocalArgs){.arg=WeaveDigestSha256,.flags=1,.a=256,.b=32},priv,hash,NULL,NULL)&&nout==256);memcpy(sig,output,256);
    assert(!request(WeaveLocalCrypto,WeaveCryptoRsaVerify,(WeaveLocalArgs){.arg=WeaveDigestSha256,.flags=1,.a=256,.b=32,.c=256},pub,hash,sig,NULL)&&!nout);
    assert(!request(WeaveLocalCrypto,WeaveCryptoRsaOaepEncrypt,(WeaveLocalArgs){.a=256,.c=3},pub,NULL,"abc",NULL)&&nout==256);memcpy(sig,output,256);
    assert(!request(WeaveLocalCrypto,WeaveCryptoRsaOaepDecrypt,(WeaveLocalArgs){.a=256,.c=256},priv,NULL,sig,NULL)&&nout==3&&!memcmp(output,"abc",3));
    puts("Local cryptography: RNG/AES-CBC/GCM/PBKDF2/Ed25519/P256/RSA2048-PSS/OAEP PASS");
}
int main(void){
    setvbuf(stdout,NULL,_IONBF,0);
    WeaveLocalCommand cmd={.action=WeaveLocalBegin,.operation=1,.size=16};
    assert(!submit(WeaveLocalCrypto,&cmd));assert(weave_deferred_begin());
    assert(submit(WeaveLocalCrypto,&cmd));assert(!submit(WeaveLocalVault,&cmd));
    cmd=(WeaveLocalCommand){.action=WeaveLocalWrite,.offset=1,.size=3};assert(!submit(WeaveLocalCrypto,&cmd));
    assert(!weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalVault,WeaveLocalCancel),NULL,NULL));
    assert(weave_deferred_svc(WEAVE_LOCAL_CALL(WeaveLocalCrypto,WeaveLocalCancel),NULL,NULL));
    cancel_tests();
    checkpoints=0;cancel_at=0;weave_deferred_crypto_hooks(&test_hooks);
    crypto_tests();
    assert(checkpoints>100);weave_deferred_crypto_hooks(NULL);
    assert(weave_deferred_local_prepare(WEAVE_MPU_CAP_LOCAL)&&checked==((1U<<WeavePermissionVault)|(1U<<WeavePermissionKeystore)|(1U<<WeavePermissionUsb)|(1U<<WeavePermissionBle)|(1U<<WeavePermissionNfc)));
    uint8_t value[2048];memset(value,0x19,sizeof(value));
    assert(!request(WeaveLocalVault,WeaveVaultStore,(WeaveLocalArgs){.a=2,.b=4,.c=2,.d=2048},"ns","name","pw",value));
    quota_full=true;
    assert(request(WeaveLocalVault,WeaveVaultStore,(WeaveLocalArgs){.a=2,.b=4,.c=2,.d=1},"ns","name","pw",value)==WEAVE_LOCAL_STORAGE_QUOTA_EXCEEDED&&!nout);
    assert(request(WeaveLocalKeystore,WeaveKeyGenerate,(WeaveLocalArgs){.arg=WeaveKeyEd25519,.a=2,.b=4,.c=2},"ns","name","pw",NULL)==WEAVE_LOCAL_STORAGE_QUOTA_EXCEEDED&&!nout);
    quota_full=false;
    assert(!request(WeaveLocalVault,WeaveVaultLoad,(WeaveLocalArgs){.a=2,.b=4,.c=2},"ns","name","pw",NULL)&&nout==2048&&!memcmp(output,value,2048));
    grants&=~(1U<<WeavePermissionVault);assert(request(WeaveLocalVault,WeaveVaultLoad,(WeaveLocalArgs){.a=2,.b=4,.c=2},"ns","name","pw",NULL)==WEAVE_LOCAL_DENIED&&!nout);
    grants=0xff;assert(!request(WeaveLocalVault,WeaveVaultDelete,(WeaveLocalArgs){.a=2,.b=4},"ns","name",NULL,NULL));
    assert(!request(WeaveLocalKeystore,WeaveKeyGenerate,(WeaveLocalArgs){.arg=WeaveKeyEd25519,.a=2,.b=4,.c=2},"ns","name","pw",NULL)&&nout==32&&output[0]==0xab);
    assert(request(WeaveLocalUsb,WeaveUsbReceive,(WeaveLocalArgs){0},NULL,NULL,NULL,NULL)==WEAVE_LOCAL_DENIED);
    assert(!request(WeaveLocalUsb,WeaveUsbAcquire,(WeaveLocalArgs){.arg=1},NULL,NULL,NULL,NULL));
    assert(!request(WeaveLocalUsb,WeaveUsbReceive,(WeaveLocalArgs){0},NULL,NULL,NULL,NULL)&&nout==64&&output[0]==0x51);
    assert(!request(WeaveLocalUsb,WeaveUsbTransmit,(WeaveLocalArgs){.a=3},"abc",NULL,NULL,NULL));
    assert(!request(WeaveLocalUsb,WeaveUsbRelease,(WeaveLocalArgs){0},NULL,NULL,NULL,NULL));
    assert(request(WeaveLocalUsb,WeaveUsbAcquire,(WeaveLocalArgs){.arg=WeaveUsbModeCdc,.flags=1},NULL,NULL,NULL,NULL)==WEAVE_LOCAL_INVALID);
    grants&=~(1U<<WeavePermissionUsb);
    assert(request(WeaveLocalUsb,WeaveUsbAcquire,(WeaveLocalArgs){.arg=WeaveUsbModeCdc},NULL,NULL,NULL,NULL)==WEAVE_LOCAL_DENIED);
    grants=0xff;assert(!request(WeaveLocalUsb,WeaveUsbAcquire,(WeaveLocalArgs){.arg=WeaveUsbModeCdc},NULL,NULL,NULL,NULL));
    assert(!request(WeaveLocalUsb,WeaveUsbReceive,(WeaveLocalArgs){.arg=WeaveUsbChannelCdc},NULL,NULL,NULL,NULL)&&nout==64);
    assert(!request(WeaveLocalUsb,WeaveUsbTransmit,(WeaveLocalArgs){.arg=WeaveUsbChannelCdc,.a=3},"abc",NULL,NULL,NULL));
    assert(!request(WeaveLocalUsb,WeaveUsbConnected,(WeaveLocalArgs){0},NULL,NULL,NULL,NULL)&&nout==1&&output[0]==1);
    WeaveBleConfig cfg={.count=1};assert(!request(WeaveLocalBle,WeaveBleAcquire,(WeaveLocalArgs){.a=sizeof(cfg)},&cfg,NULL,NULL,NULL));
    assert(!request(WeaveLocalBle,WeaveBleGetState,(WeaveLocalArgs){0},NULL,NULL,NULL,NULL)&&nout==5&&output[0]==42&&output[4]==1);
    assert(!request(WeaveLocalBle,WeaveBleReceive,(WeaveLocalArgs){.arg=42},NULL,NULL,NULL,NULL)&&nout==4&&!memcmp(output+1,"abc",3));
    assert(!request(WeaveLocalBle,WeaveBleUpdate,(WeaveLocalArgs){.arg=42,.a=3},"abc",NULL,NULL,NULL));
    assert(!request(WeaveLocalNfc,WeaveNfcAcquire,(WeaveLocalArgs){0},NULL,NULL,NULL,NULL));
    assert(!request(WeaveLocalNfc,WeaveNfcReceive,(WeaveLocalArgs){0},NULL,NULL,NULL,NULL)&&nout==1040&&output[0]==23&&output[8]==27&&output[16]==0x25);
    assert(!request(WeaveLocalNfc,WeaveNfcRespond,(WeaveLocalArgs){.arg=23,.a=3},"abc",NULL,NULL,NULL));
    assert(!weave_deferred_local_prepare(WEAVE_MPU_CAP_LOCAL));assert(weave_deferred_local_finish()&&release_count==4&&!usb_token&&!ble_token&&!nfc_token);
    weave_deferred_end();assert(!submit(WeaveLocalCrypto,&cmd));assert(weave_deferred_begin());WeaveLocalReply r;assert(poll(WeaveLocalCrypto,0,&r)&&r.state==WEAVE_MPU_DEFER_IDLE&&!r.size);weave_deferred_end();
    puts("Local mailbox: staged copy, groups, paging, permission revocation, storage/keystore/USB/BLE/NFC adapters and cleanup PASS (native peripheral and storage doubles)");
}
