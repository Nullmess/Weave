#ifdef WEAVE_RESTRICTED_FAP
#include "weave_deferred.h"
#include "weave.h"
#include "weave_permissions.h"
#include <furi.h>

/* Only the privileged coordinator can acquire this record or call the native
 * network API. A stable private context scopes sessions and callbacks to it. */
static Weave* network;
static uint8_t owner;
static void reply(const WeaveResponse* r,void* context) {
    if(context!=&owner || !r) return;
    weave_deferred_network_reply(r->status,r->http_status,r->data,r->size,r->offset,r->total,r->more);
}
bool weave_deferred_network_prepare(uint32_t capabilities) {
    if(network) return false;
    if((capabilities & WEAVE_MPU_CAP_HTTP) && !weave_permission_check(WeavePermissionHttp)) return false;
    if((capabilities & WEAVE_MPU_CAP_SOCKET) && !weave_permission_check(WeavePermissionSocket)) return false;
    return true;
}
uint32_t weave_deferred_network_start(uint32_t operation,const WeaveDeferredNetRequest* r) {
    const bool http=operation==WEAVE_MPU_CALL_NET_HTTP;
    if(!r || (!http && operation!=WEAVE_MPU_CALL_NET_SOCKET)) return WeaveStatusInvalid;
    /* User consent is obtained before launching the isolated task; don't
     * enter a consent dialog from the request-processing loop. */
    if(!weave_permission_has(http?WeavePermissionHttp:WeavePermissionSocket)) return WeaveStatusDenied;
    if(!network) network=furi_record_open(RECORD_WEAVE);
    if(!network) return WeaveStatusOffline;
    if(http) {
        static const char* const methods[]={"GET","HEAD","POST","PUT","PATCH","DELETE"};
        if(r->kind>=sizeof(methods)/sizeof(methods[0])) return WeaveStatusInvalid;
        return weave_http_request(network,methods[r->kind],r->target,r->body,r->body_size,reply,&owner);
    }
    const WeaveSocketType kind=(WeaveSocketType)r->kind;
    switch(r->action) {
    case WeaveDeferredNetOpen: return weave_socket_open(network,kind,r->target,r->id,reply,&owner);
    case WeaveDeferredNetSend: return weave_socket_send(network,kind,r->id,r->body,r->body_size,reply,&owner);
    case WeaveDeferredNetReceive: return weave_socket_receive(network,kind,r->id,reply,&owner);
    case WeaveDeferredNetClose: return weave_socket_close(network,kind,r->id,reply,&owner);
    default: return WeaveStatusInvalid;
    }
}
bool weave_deferred_network_release(void) {
    if(!network) return true;
    if(!weave_context_release(network,&owner,1000U)) return false;
    furi_record_close(RECORD_WEAVE); network=NULL; return true;
}
#endif
