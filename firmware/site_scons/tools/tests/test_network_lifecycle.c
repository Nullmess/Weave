#include "weave_i.h"
#include "weave_internal.h"
#include "weave_permissions.h"
#include "weave_deferred.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char* caller="app-a";
static uint32_t tick;
static bool memory_ok=true, permission=true;
static Weave* record;
static unsigned record_refs;
void* furi_record_open(const char* name){assert(!strcmp(name,RECORD_WEAVE)&&record);record_refs++;return record;}
void furi_record_close(const char* name){assert(!strcmp(name,RECORD_WEAVE)&&record_refs);record_refs--;}
bool weave_permission_has(WeavePermission p){(void)p;return permission;}
static unsigned replies, transport_events, socket_events;
int furi_mutex_acquire(FuriMutex* m,int wait){(void)wait;assert(!m->held);m->held=true;return 0;}
int furi_mutex_release(FuriMutex* m){assert(m->held);m->held=false;return 0;}
int32_t furi_kernel_lock(void){return 0;}
void furi_kernel_unlock(void){}
size_t memmgr_heap_get_max_free_block(void){return memory_ok?100000:0;}
uint32_t furi_get_tick(void){return tick;}
uint32_t furi_ms_to_ticks(uint32_t ms){return ms;}
void furi_delay_ms(uint32_t ms){tick+=ms;}
const char* weave_caller_appid(void){return caller;}
bool weave_permission_check(WeavePermission p){return weave_permission_has(p);}
static void reply(const WeaveResponse* r,void* ctx){(void)r;(void)ctx;replies++;}
static void transport(WeaveTransport t,void* ctx){(void)t;(void)ctx;transport_events++;}
static void socket_event(const WeaveSocketEvent* e,void* ctx){(void)e;(void)ctx;socket_events++;}
static WeaveRequest poll(Weave* w){WeaveRequest req={0};assert(weave_gateway_poll(w,&req));return req;}
static void complete(Weave* w,WeaveRequest req,uint16_t session){
    const WeaveResponse r={.id=req.id,.status=WeaveStatusOk,.http_status=session};
    assert(weave_gateway_reply(w,&r));
}
static void open_socket(Weave* w,uint16_t session,void* ctx){
    assert(weave_socket_open(w,WeaveSocketTcp,"example.org",443,reply,ctx)==WeaveStatusOk);
    complete(w,poll(w),session);
}
static void service(void){weave_deferred_network_service(weave_deferred_network_start,weave_deferred_network_release);}
static bool net_submit(uint32_t op,const WeaveDeferredNetRequest* r){return weave_deferred_svc(op,(const uint8_t*)r,NULL);}
static WeaveDeferredNetReply net_poll(uint32_t offset){
    WeaveDeferredNetReply reply;
    assert(weave_deferred_svc(WEAVE_MPU_CALL_NET_POLL,(const uint8_t*)&offset,(uint8_t*)&reply));
    return reply;
}
static void restricted_network(Weave* w){
    record=w; caller="isolated"; weave_gateway_attach(w,WeaveTransportUsb);
    permission=false;assert(!weave_deferred_network_prepare(WEAVE_MPU_CAP_HTTP));
    permission=true;assert(weave_deferred_network_prepare(WEAVE_MPU_CAP_NETWORK_IO));
    assert(weave_deferred_begin());
    WeaveDeferredNetRequest r={.kind=0,.target="https://example.org"};
    assert(net_submit(WEAVE_MPU_CALL_NET_HTTP,&r));
    assert(!net_submit(WEAVE_MPU_CALL_NET_HTTP,&r));
    memset(&r,0,sizeof(r)); /* copy-on-submit */
    service();assert(net_poll(0).state==WEAVE_MPU_DEFER_PENDING);
    WeaveRequest req=poll(w);assert(!strcmp(req.method,"GET")&&!strcmp(req.target,"https://example.org"));
    uint8_t bytes[100];for(unsigned i=0;i<sizeof(bytes);++i)bytes[i]=(uint8_t)i;
    assert(weave_gateway_reply(w,&(WeaveResponse){.id=req.id,.status=WeaveStatusOk,.http_status=200,.data=bytes,.size=60,.total=100,.more=true}));
    assert(net_poll(0).state==WEAVE_MPU_DEFER_PENDING);
    assert(weave_gateway_reply(w,&(WeaveResponse){.id=req.id,.status=WeaveStatusOk,.http_status=200,.data=bytes+60,.size=40,.offset=60,.total=100}));
    WeaveDeferredNetReply n=net_poll(48);assert(n.state==WEAVE_MPU_DEFER_DONE&&n.code==200&&n.size==100&&!memcmp(n.body,bytes+48,48));
    n=net_poll(96);assert(!memcmp(n.body,bytes+96,4)&&n.body[4]==0);
    uint32_t invalid_offset=101;assert(!weave_deferred_svc(WEAVE_MPU_CALL_NET_POLL,(uint8_t*)&invalid_offset,(uint8_t*)&n));
    r=(WeaveDeferredNetRequest){.kind=0,.target="https://example.org"};
    assert(net_submit(WEAVE_MPU_CALL_NET_HTTP,&r));service();req=poll(w);
    uint8_t large[512]={0};assert(weave_gateway_reply(w,&(WeaveResponse){.id=req.id,.data=large,.size=512,.total=513,.more=true}));
    assert(net_poll(0).state==WEAVE_MPU_DEFER_PENDING);
    assert(weave_gateway_reply(w,&(WeaveResponse){.id=req.id,.data=large,.size=1,.offset=512,.total=513}));
    n=net_poll(0);assert(n.state==WEAVE_MPU_DEFER_FAILED&&n.status==WeaveStatusTooLarge&&!n.size);
    /* Socket context is tied to the privileged adapter, not to a user pointer. */
    for(uint8_t kind=0;kind<3;++kind){
        r=(WeaveDeferredNetRequest){.kind=kind,.id=kind==2?0:443};
        strcpy(r.target,kind==2?"wss://example.org":"example.org");
        assert(net_submit(WEAVE_MPU_CALL_NET_SOCKET,&r));service();req=poll(w);
        assert(!strcmp(req.method,kind==0?"TCP_OPEN":kind==1?"UDP_OPEN":"WS_OPEN"));complete(w,req,42);
        n=net_poll(0);assert(n.state==WEAVE_MPU_DEFER_DONE&&n.code==42);
        r=(WeaveDeferredNetRequest){.kind=kind,.id=42,.action=WeaveDeferredNetSend,.body_size=1,.body={7}};
        assert(net_submit(WEAVE_MPU_CALL_NET_SOCKET,&r));service();req=poll(w);assert(req.body_size==1&&req.body[0]==7);complete(w,req,0);
        r.action=WeaveDeferredNetReceive;r.body_size=0;
        assert(net_submit(WEAVE_MPU_CALL_NET_SOCKET,&r));service();req=poll(w);complete(w,req,0);
        r.action=WeaveDeferredNetClose;assert(net_submit(WEAVE_MPU_CALL_NET_SOCKET,&r));service();req=poll(w);complete(w,req,0);
    }
    r=(WeaveDeferredNetRequest){.kind=0,.id=42,.action=WeaveDeferredNetReceive};
    assert(net_submit(WEAVE_MPU_CALL_NET_SOCKET,&r));service();n=net_poll(0);assert(n.state==WEAVE_MPU_DEFER_FAILED&&n.status==WeaveStatusDenied);
    r=(WeaveDeferredNetRequest){.kind=0,.id=443,.target="example.org"};
    assert(net_submit(WEAVE_MPU_CALL_NET_SOCKET,&r));service();req=poll(w);
    assert(weave_deferred_svc(WEAVE_MPU_CALL_NET_CANCEL,NULL,NULL));service();assert(net_poll(0).state==WEAVE_MPU_DEFER_IDLE&&!record_refs);
    complete(w,req,43); /* late OPEN must be closed, not delivered to new request */
    req=poll(w);assert(!strcmp(req.method,"TCP_CLOSE")&&!strcmp(req.target,"43"));complete(w,req,0);
    r=(WeaveDeferredNetRequest){.kind=0,.target="https://example.org"};
    assert(net_submit(WEAVE_MPU_CALL_NET_HTTP,&r));service();req=poll(w);
    weave_gateway_attach(w,WeaveTransportNone);n=net_poll(0);assert(n.state==WEAVE_MPU_DEFER_FAILED&&n.status==WeaveStatusOffline);
    assert(weave_deferred_network_finish(weave_deferred_network_release));weave_deferred_end();assert(!record_refs&&!w->queue);
    puts("Restricted network: actual HTTP/socket FIFO, paged replies, overflow, permissions, stale sessions, cancellation, transport loss PASS");
}
int main(void){
    FuriMutex m={0}; Weave w={.mutex=&m,.transport=WeaveTransportUsb};
    uint32_t status=99; weave_gateway_attach(&w,WeaveTransportUsb);
    assert(weave_deferred_network_status(&status)&&status==2);
    int context=0;
    /* Shared NULL and non-NULL contexts may not route across app identities. */
    assert(weave_transport_subscribe(&w,transport,NULL));
    assert(weave_socket_subscribe_events(&w,socket_event,NULL));
    open_socket(&w,10,NULL);
    assert(weave_socket_watch(&w,WeaveSocketTcp,10,true,reply,NULL)==WeaveStatusOk);
    complete(&w,poll(&w),0);
    caller="app-b";
    assert(weave_transport_subscribe(&w,transport,NULL));
    assert(weave_socket_subscribe_events(&w,socket_event,NULL));
    assert(weave_socket_send(&w,WeaveSocketTcp,10,(const uint8_t*)"x",1,reply,NULL)==WeaveStatusDenied);
    weave_gateway_socket_event(&w,&(WeaveSocketEvent){.type=WeaveSocketTcp,.session=10});
    assert(socket_events==1);
    /* Queue an OPEN already transmitted by the gateway and another pending A request. */
    caller="app-a";
    assert(weave_socket_open(&w,WeaveSocketTcp,"example.org",443,reply,&context)==WeaveStatusOk);
    WeaveRequest pending=poll(&w);
    assert(weave_http_get(&w,"https://example.org",reply,NULL)==WeaveStatusOk);
    caller="app-b";
    assert(weave_http_get(&w,"https://example.org",reply,&context)==WeaveStatusOk);
    assert(weave_network_release_owner(&w,"app-a",0));
    caller="app-a";
    assert(weave_http_get(&w,"https://example.org",reply,NULL)==WeaveStatusDenied);
    assert(!weave_transport_subscribe(&w,transport,&context));
    const unsigned before=replies;
    complete(&w,pending,11); /* Late OPEN: no FAP callback, CLOSE queued. */
    assert(replies==before);
    WeaveRequest req=poll(&w); assert(!strcmp(req.method,"GET")); complete(&w,req,0);
    assert(replies==before+1);
    req=poll(&w);assert(!strcmp(req.method,"TCP_CLOSE")&&!strcmp(req.target,"10"));complete(&w,req,0);
    req=poll(&w);assert(!strcmp(req.method,"TCP_CLOSE")&&!strcmp(req.target,"11"));complete(&w,req,0);
    assert(!w.queue && !w.closing_count);
    weave_gateway_attach(&w,WeaveTransportBle);assert(transport_events==1); /* only B */
    assert(weave_deferred_network_status(&status)&&status==1);
    /* In-progress callbacks make loader wait even with NULL context. */
    furi_mutex_acquire(&m,0);weave_callback_started_locked(&w,NULL,"app-a");weave_callback_started_locked(&w,NULL,"app-b");furi_mutex_release(&m);
    assert(!weave_network_release_owner(&w,"app-a",3));
    weave_callback_finished(&w,NULL,"app-a");assert(weave_network_release_owner(&w,"app-a",0));
    weave_callback_finished(&w,NULL,"app-b");weave_network_finish_owner(&w,"app-a");
    /* All eight slots reserved; ninth OPEN denied, no orphan on exhaustion. */
    for(uint16_t i=1;i<=WEAVE_TRACKED_SESSIONS;i++) open_socket(&w,i,&context);
    assert(weave_socket_open(&w,WeaveSocketTcp,"example.org",443,reply,&context)==WeaveStatusBusy);
    /* Simulated allocation failure: all close IDs retained for retry. */
    memory_ok=false;assert(weave_context_release(&w,&context,0));assert(w.closing_count==WEAVE_TRACKED_SESSIONS);
    WeaveRequest empty;assert(!weave_gateway_poll(&w,&empty));memory_ok=true;
    for(uint16_t i=1;i<=WEAVE_TRACKED_SESSIONS;i++){req=poll(&w);assert(!strcmp(req.method,"TCP_CLOSE"));assert((unsigned)atoi(req.target)==i);complete(&w,req,0);}
    assert(!w.queue&&!w.closing_count&&!w.callbacks_active);
    weave_gateway_attach(&w,WeaveTransportNone);
    assert(weave_deferred_network_status(&status)&&status==0);
    puts("Network owner routing, NULL contexts, late OPEN cleanup, draining, capacity, retry: PASS");
    restricted_network(&w);
}
