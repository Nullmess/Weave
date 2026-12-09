#include "weave_deferred.h"
#include "weave_crypto_cancel.h"
#include <stdatomic.h>
#include <string.h>
#include "weave.h"
/* State publishes the scalar result. The single isolated task and its owner
 * never run simultaneously. Poll is nondestructive so a rejected output
 * buffer never loses the reply. */
enum { Disabled=4U, Running=5U };
static _Atomic uint32_t state=Disabled;
static uint32_t result;
enum { NetCancel=6U, NetQuarantine=7U };
static _Atomic uint32_t net_state=Disabled;
static WeaveDeferredNetRequest net_request;
static WeaveDeferredNetReply net_reply;
static uint32_t net_operation;
static bool net_invalid, net_started;
static uint32_t net_total, net_code, net_error;
static uint8_t net_body[WEAVE_MPU_NET_MAX_RESPONSE];
enum { LocalCancelling=9U, LocalCommitting=10U };
static _Atomic uint32_t local_state=Disabled;
static _Atomic(const WeaveDeferredCryptoHooks*) crypto_hooks;
static uint32_t local_group, local_operation, local_length, local_received, local_result, local_output_size;
static uint8_t local_input[WEAVE_LOCAL_MAX_INPUT], local_output[WEAVE_LOCAL_MAX_OUTPUT];
static void local_wipe(void* ptr,size_t n) {
    volatile uint8_t* p=ptr; while(n--) *p++=0;
}
static void clear_local(void) {
    local_wipe(local_input,sizeof(local_input)); local_wipe(local_output,sizeof(local_output));
    local_group=local_operation=local_length=local_received=local_result=local_output_size=0;
}
static bool local_cancellable(void) {
    return local_group==WeaveLocalCrypto ||
        (local_group==WeaveLocalVault && local_operation!=WeaveVaultDelete) ||
        (local_group==WeaveLocalKeystore && local_operation!=WeaveKeyDelete);
}
void weave_deferred_crypto_hooks(const WeaveDeferredCryptoHooks* hooks) {
    atomic_store_explicit(&crypto_hooks,hooks,memory_order_release);
}
#ifdef WEAVE_RESTRICTED_FAP
static const WeaveDeferredCryptoHooks* owner_hooks(void) {
    const WeaveDeferredCryptoHooks* h=atomic_load_explicit(&crypto_hooks,memory_order_acquire);
    return h && h->is_owner && h->is_owner()?h:NULL;
}
bool weave_deferred_crypto_checkpoint(void) {
    const WeaveDeferredCryptoHooks* h=owner_hooks();
    if(!h) return true;
    uint32_t current=atomic_load_explicit(&local_state,memory_order_acquire);
    if(current==LocalCancelling) return false;
    if(current!=Running || !local_cancellable()) return true;
    if(!h->continue_run || !h->continue_run()) {
        atomic_store_explicit(&local_state,LocalCancelling,memory_order_release);
        return false;
    }
    return atomic_load_explicit(&local_state,memory_order_acquire)!=LocalCancelling;
}
bool weave_deferred_crypto_commit(void) {
    if(!owner_hooks()) return true;
    if(!weave_deferred_crypto_checkpoint()) return false;
    uint32_t current=atomic_load_explicit(&local_state,memory_order_acquire);
    if(current==Running && local_cancellable()) {
        return atomic_compare_exchange_strong_explicit(&local_state,&current,LocalCommitting,
            memory_order_acq_rel,memory_order_acquire);
    }
    return current!=LocalCancelling;
}
#endif
static void local_cancelled(void) {
    local_wipe(local_input,sizeof(local_input)); local_wipe(local_output,sizeof(local_output));
    local_result=WEAVE_LOCAL_CANCELLED; local_output_size=0;
    atomic_store_explicit(&local_state,WEAVE_MPU_DEFER_FAILED,memory_order_release);
}
static bool local_svc(uint32_t op,const uint8_t* input,uint8_t* output) {
    const uint32_t group=(op-WEAVE_MPU_CALL_LOCAL_FIRST)/3U, kind=(op-WEAVE_MPU_CALL_LOCAL_FIRST)%3U;
    const uint32_t current=atomic_load_explicit(&local_state,memory_order_acquire);
    if(current==Disabled || group>=WEAVE_MPU_LOCAL_GROUPS) return false;
    if(kind==WeaveLocalPoll) {
        if(!input || !output || (current!=WEAVE_MPU_DEFER_IDLE && group!=local_group)) return false;
        uint32_t offset=0; memcpy(&offset,input,4);
        WeaveLocalReply r={.state=(current==Running || current==LocalCancelling || current==LocalCommitting)?WEAVE_MPU_DEFER_PENDING:current};
        if(current==WEAVE_MPU_DEFER_DONE || current==WEAVE_MPU_DEFER_FAILED) {
            r.status=local_result; r.size=local_output_size;
            if(offset>r.size) return false;
            size_t n=r.size-offset; if(n>sizeof(r.body)) n=sizeof(r.body);
            memcpy(r.body,local_output+offset,n);
        } else if(offset) return false;
        memcpy(output,&r,sizeof(r)); local_wipe(&r,sizeof(r)); return true;
    }
    if(kind==WeaveLocalCancel) {
        if(current!=WEAVE_MPU_DEFER_IDLE && group!=local_group) return false;
        if(current==LocalCommitting) return false;
        if(current==LocalCancelling) return true;
        if(current==Running) {
            if(!local_cancellable()) return false;
            atomic_store_explicit(&local_state,LocalCancelling,memory_order_release);
            return true; /* native stack still owns the buffers */
        }
        if(current==WEAVE_MPU_DEFER_PENDING && local_cancellable()) {
            local_cancelled(); return true;
        }
        clear_local(); atomic_store_explicit(&local_state,WEAVE_MPU_DEFER_IDLE,memory_order_release); return true;
    }
    if(!input || current==Running || current==LocalCancelling || current==LocalCommitting || current==WEAVE_MPU_DEFER_PENDING) return false;
    WeaveLocalCommand c; memcpy(&c,input,sizeof(c)); bool ok=false;
    if(c.action==WeaveLocalBegin && current!=WEAVE_LOCAL_STAGING && c.operation && !c.offset && c.size<=sizeof(local_input)) {
        clear_local(); local_group=group; local_operation=c.operation; local_length=c.size;
        atomic_store_explicit(&local_state,WEAVE_LOCAL_STAGING,memory_order_release); ok=true;
    } else if(current==WEAVE_LOCAL_STAGING && group==local_group && !c.operation) {
        if(c.action==WeaveLocalWrite && c.size && c.size<=sizeof(c.body) && c.offset==local_received && c.size<=local_length-local_received) {
            memcpy(local_input+c.offset,c.body,c.size); local_received+=c.size; ok=true;
        } else if(c.action==WeaveLocalCommit && !c.offset && !c.size && local_received==local_length) {
            atomic_store_explicit(&local_state,WEAVE_MPU_DEFER_PENDING,memory_order_release); ok=true;
        }
    }
    local_wipe(&c,sizeof(c)); return ok;
}
void weave_deferred_local_service(uint32_t (*execute)(uint32_t,uint32_t,const uint8_t*,size_t,uint8_t*,size_t*)) {
    uint32_t expected=WEAVE_MPU_DEFER_PENDING;
    if(!atomic_compare_exchange_strong_explicit(&local_state,&expected,Running,
        memory_order_acq_rel,memory_order_acquire)) return;
    size_t n=sizeof(local_output);
    uint32_t status=WEAVE_LOCAL_DENIED;
    if(atomic_load_explicit(&local_state,memory_order_acquire)!=LocalCancelling && weave_deferred_crypto_checkpoint()) {
        if(execute) status=execute(local_group,local_operation,local_input,local_length,local_output,&n);
        (void)weave_deferred_crypto_checkpoint();
    }
    local_wipe(local_input,sizeof(local_input));
    if(status || n>sizeof(local_output)) { local_wipe(local_output,sizeof(local_output)); n=0; if(!status) status=WEAVE_LOCAL_FAILED; }
    local_result=status; local_output_size=n;
    const uint32_t terminal=status?WEAVE_MPU_DEFER_FAILED:WEAVE_MPU_DEFER_DONE;
    expected=Running;
    if(atomic_compare_exchange_strong_explicit(&local_state,&expected,terminal,
        memory_order_acq_rel,memory_order_acquire)) return;
    if(expected==LocalCommitting) {
        atomic_store_explicit(&local_state,terminal,memory_order_release); return;
    }
    /* Cancellation won the publication race. No partial result can escape. */
    local_cancelled();
}
static void clear_net(void) {
    volatile uint8_t* p=(volatile uint8_t*)&net_request;
    for(size_t i=0;i<sizeof(net_request);++i) p[i]=0;
    p=(volatile uint8_t*)&net_reply;
    for(size_t i=0;i<sizeof(net_reply);++i) p[i]=0;
    p=net_body;
    for(size_t i=0;i<sizeof(net_body);++i) p[i]=0;
    net_operation=net_total=net_code=net_error=0; net_invalid=net_started=false;
}
static bool net_accept(uint32_t op,const WeaveDeferredNetRequest* r) {
    if(r->reserved || r->body_size>sizeof(r->body) || !memchr(r->target,0,sizeof(r->target))) return false;
    if(op==WEAVE_MPU_CALL_NET_HTTP) {
        if(r->action || r->id || r->kind>5U || !r->target[0] || (r->kind<2U && r->body_size)) return false;
    } else if(op==WEAVE_MPU_CALL_NET_SOCKET) {
        if(r->kind>2U || r->action>WeaveDeferredNetClose) return false;
        if(r->action==WeaveDeferredNetOpen) {
            if(!r->target[0] || r->body_size || (r->kind!=2U && !r->id) || (r->kind==2U && r->id)) return false;
        } else if(!r->id || r->target[0] || (r->action!=WeaveDeferredNetSend && r->body_size)) return false;
    } else return false;
    clear_net(); net_request=*r; net_operation=op;
    atomic_store_explicit(&net_state,WEAVE_MPU_DEFER_PENDING,memory_order_release); return true;
}
static bool net_svc(uint32_t op,const uint8_t* input,uint8_t* output) {
    const uint32_t current=atomic_load_explicit(&net_state,memory_order_acquire);
    if(current==Disabled || current==NetQuarantine) return false;
    if(op==WEAVE_MPU_CALL_NET_POLL) {
        if(!output) return false;
        WeaveDeferredNetReply reply={0};
        if(current==WEAVE_MPU_DEFER_DONE || current==WEAVE_MPU_DEFER_FAILED) {
            reply=net_reply;
            uint32_t offset=0;
            if(input) for(unsigned i=0;i<4U;++i) offset|=(uint32_t)input[i]<<(8U*i);
            if(offset>reply.size) { local_wipe(&reply,sizeof(reply)); return false; }
            const size_t remaining=reply.size-offset;
            memcpy(reply.body,net_body+offset,remaining<sizeof(reply.body)?remaining:sizeof(reply.body));
        }
        reply.state=(current==Running || current==NetCancel)?WEAVE_MPU_DEFER_PENDING:current;
        memcpy(output,&reply,sizeof(reply)); local_wipe(&reply,sizeof(reply)); return true;
    }
    if(op==WEAVE_MPU_CALL_NET_CANCEL) {
        atomic_store_explicit(&net_state,NetCancel,memory_order_release); return true;
    }
    if(!input || current==Running || current==NetCancel || current==WEAVE_MPU_DEFER_PENDING) return false;
    WeaveDeferredNetRequest r;
    memcpy(&r,input,sizeof(r));
    bool accepted=net_accept(op,&r);
    local_wipe(&r,sizeof(r)); /* The stack copy may hold a POST body or tokens. */
    return accepted;
}
static void put32(uint8_t* p, uint32_t n) {
    for(unsigned i=0;i<4;++i) p[i]=(uint8_t)(n>>(8U*i));
}
bool weave_deferred_begin(void) {
    if(atomic_load_explicit(&state,memory_order_acquire)!=Disabled) return false;
    if(atomic_load_explicit(&net_state,memory_order_acquire)!=NetQuarantine) {
        clear_net(); atomic_store_explicit(&net_state,WEAVE_MPU_DEFER_IDLE,memory_order_release);
    }
    clear_local(); atomic_store_explicit(&local_state,WEAVE_MPU_DEFER_IDLE,memory_order_release);
    result=0;
    atomic_store_explicit(&state,WEAVE_MPU_DEFER_IDLE,memory_order_release);
    return true;
}
void weave_deferred_end(void) {
    weave_deferred_crypto_hooks(NULL);
    clear_local(); atomic_store_explicit(&local_state,Disabled,memory_order_release);
    const uint32_t n=atomic_load_explicit(&net_state,memory_order_acquire);
    if(n!=NetQuarantine) {
        /* Production must drain callbacks before ending the mailbox. */
        if(n==Running || n==NetCancel) atomic_store_explicit(&net_state,NetQuarantine,memory_order_release);
        else { clear_net(); atomic_store_explicit(&net_state,Disabled,memory_order_release); }
    }
    result=0;
    atomic_store_explicit(&state,Disabled,memory_order_release);
}
bool weave_deferred_svc(uint32_t operation, const uint8_t* input, uint8_t* output) {
    const uint32_t current=atomic_load_explicit(&state,memory_order_acquire);
    if(current==Disabled) return false;
    if(operation>=WEAVE_MPU_CALL_LOCAL_FIRST && operation<=WEAVE_MPU_CALL_LOCAL_LAST)
        return local_svc(operation,input,output);
    if(operation>=WEAVE_MPU_CALL_NET_HTTP && operation<=WEAVE_MPU_CALL_NET_CANCEL)
        return net_svc(operation,input,output);
    if(operation==WEAVE_MPU_CALL_DEFER_SUBMIT) {
        if(!input || input[0]!=WEAVE_MPU_DEFER_NETWORK_STATUS || input[1] || input[2] || input[3] ||
           current==WEAVE_MPU_DEFER_PENDING || current==Running) return false;
        result=0;
        atomic_store_explicit(&state,WEAVE_MPU_DEFER_PENDING,memory_order_release);
        return true;
    }
    if(operation!=WEAVE_MPU_CALL_DEFER_POLL || !output) return false;
    put32(output,current==Running?WEAVE_MPU_DEFER_PENDING:current);
    put32(output+4,current==WEAVE_MPU_DEFER_DONE?result:0U);
    return true;
}
void weave_deferred_service(bool (*network_status)(uint32_t*)) {
    if(atomic_load_explicit(&state,memory_order_acquire)!=WEAVE_MPU_DEFER_PENDING) return;
    atomic_store_explicit(&state,Running,memory_order_release);
    uint32_t value=0;
    const bool ok=network_status && network_status(&value) && value<=2U;
    result=ok?value:0;
    atomic_store_explicit(&state,ok?WEAVE_MPU_DEFER_DONE:WEAVE_MPU_DEFER_FAILED,memory_order_release);
}

void weave_deferred_network_service(uint32_t (*start)(uint32_t,const WeaveDeferredNetRequest*), bool (*release)(void)) {
    const uint32_t n=atomic_load_explicit(&net_state,memory_order_acquire);
    if(n==NetCancel) {
        if(release && release()) {
            clear_net(); atomic_store_explicit(&net_state,WEAVE_MPU_DEFER_IDLE,memory_order_release);
        } else atomic_store_explicit(&net_state,NetQuarantine,memory_order_release);
        return;
    }
    if(n!=WEAVE_MPU_DEFER_PENDING) return;
    atomic_store_explicit(&net_state,Running,memory_order_release);
    const uint32_t status=start?start(net_operation,&net_request):WeaveStatusDenied;
    if(status && atomic_load_explicit(&net_state,memory_order_acquire)==Running) {
        net_reply.status=status;
        uint32_t expected=Running;
        atomic_compare_exchange_strong_explicit(&net_state,&expected,WEAVE_MPU_DEFER_FAILED,
            memory_order_release,memory_order_relaxed);
    }
}
void weave_deferred_network_reply(uint32_t status,uint32_t code,const uint8_t* data,size_t size,uint32_t offset,uint32_t total,bool more) {
    if(atomic_load_explicit(&net_state,memory_order_acquire)!=Running) return;
    /* Do not publish an oversized/invalid stream early: its remaining
     * callbacks must drain before the next request can be submitted. */
    if(!net_started) { net_total=total; net_code=code; net_started=true; }
    if(status || total>sizeof(net_body) || total!=net_total || code!=net_code ||
       offset!=net_reply.size || offset>total || size>total-offset ||
       (size && !data) || (more && !size) || more!=(offset+size<total)) {
        net_invalid=true;
        if(!net_error) net_error=status?status:(total>sizeof(net_body)?WeaveStatusTooLarge:WeaveStatusRemoteError);
    }
    if(!net_invalid) {
        if(size) memcpy(net_body+offset,data,size);
        net_reply.size+=size;
    }
    if(!more) {
        if(net_invalid) {
            memset(&net_reply,0,sizeof(net_reply));
            net_reply.status=net_error;
        } else { net_reply.status=status; net_reply.code=code; }
        /* SVC cancellation may have preempted this callback. Never undo it. */
        uint32_t expected=Running;
        atomic_compare_exchange_strong_explicit(&net_state,&expected,
            net_invalid?WEAVE_MPU_DEFER_FAILED:WEAVE_MPU_DEFER_DONE,memory_order_release,memory_order_relaxed);
    }
}
bool weave_deferred_network_finish(bool (*release)(void)) {
    const uint32_t n=atomic_load_explicit(&net_state,memory_order_acquire);
    if(n==NetQuarantine) return false;
    if(n==Disabled) return true;
    atomic_store_explicit(&net_state,NetCancel,memory_order_release);
    if(release && release()) {
        clear_net(); atomic_store_explicit(&net_state,Disabled,memory_order_release); return true;
    }
    atomic_store_explicit(&net_state,NetQuarantine,memory_order_release); return false;
}
