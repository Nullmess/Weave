#include "weave_permissions.h"
#include "weave_i.h"
#include "weave_internal.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include <stdlib.h>
#include <furi/core/memmgr_heap.h>

static void weave_cleanup_reply(const WeaveResponse* response, void* context) {
    (void)response;
    (void)context;
}

bool weave_queue_reserve_locked(Weave* weave) {
    if(weave->queue) return true;
    const size_t size = WEAVE_QUEUE_MAX * sizeof(WeaveOperation);
    const int32_t lock = furi_kernel_lock();
    WeaveOperation* queue = NULL;
    if(memmgr_heap_get_max_free_block() >= size + 1024U)
        queue = malloc(size);
    if(lock == 0) furi_kernel_unlock();
    if(!queue) return false;
    memset(queue, 0, WEAVE_QUEUE_MAX * sizeof(WeaveOperation));
    weave->queue = queue;
    return true;
}

void weave_queue_release_if_idle_locked(Weave* weave) {
    if(weave->queue_count == 0 && weave->queue) {
        free(weave->queue);
        weave->queue = NULL;
    }
}

/* Queues a best-effort remote CLOSE for sockets owned by an unloaded FAP.
 * Call only while holding the Weave mutex. The worker never runs FAP code
 * for these cleanup requests. */
void weave_flush_cleanup_locked(Weave* weave) {
    if(weave->closing_count && weave->queue_count < WEAVE_QUEUE_MAX &&
       weave->transport != WeaveTransportNone &&
       !weave_queue_reserve_locked(weave)) return;
    while(weave->closing_count && weave->queue_count < WEAVE_QUEUE_MAX &&
          weave->transport != WeaveTransportNone) {
        const WeaveTrackedSession session = weave->closing_sessions[0];
        for(size_t i = 1; i < weave->closing_count; i++)
            weave->closing_sessions[i-1] = weave->closing_sessions[i];
        weave->closing_count--;
        memset(&weave->closing_sessions[weave->closing_count],0,sizeof(WeaveTrackedSession));
        WeaveOperation* op = &weave->queue[weave->queue_count++];
        memset(op,0,sizeof(*op));
        if(++weave->next_id == 0) ++weave->next_id;
        op->request.id = weave->next_id;
        const char* method = session.type == WeaveSocketTcp ? "TCP_CLOSE" :
                             session.type == WeaveSocketUdp ? "UDP_CLOSE" : "WS_CLOSE";
        strcpy(op->request.method,method);
        snprintf(op->request.target,sizeof(op->request.target),"%u",session.id);
        op->callback = weave_cleanup_reply;
    }
}

/* Release may race with a callback already selected for invocation.
 * Accounting happens under weave->mutex before the callback is dispatched. */
void weave_callback_started_locked(Weave* weave, void* context, const char* appid) {
    WeaveActiveCallback* free_slot = NULL;
    for(size_t i = 0; i < COUNT_OF(weave->callbacks_by_context); i++) {
        WeaveActiveCallback* slot = &weave->callbacks_by_context[i];
        if(slot->count && slot->context == context && !strcmp(slot->appid, appid)) {
            furi_check(slot->count != UINT16_MAX);
            slot->count++;
            weave->callbacks_active++;
            return;
        }
        if(!slot->count && !free_slot) free_slot = slot;
    }
    furi_check(free_slot);
    free_slot->context = context;
    strcpy(free_slot->appid, appid);
    free_slot->count = 1;
    weave->callbacks_active++;
}
void weave_callback_finished(Weave* weave, void* context, const char* appid) {
    furi_mutex_acquire(weave->mutex, FuriWaitForever);
    furi_check(weave->callbacks_active != 0);
    bool found = false;
    for(size_t i = 0; i < COUNT_OF(weave->callbacks_by_context); i++) {
        WeaveActiveCallback* slot = &weave->callbacks_by_context[i];
        if(slot->count && slot->context == context && !strcmp(slot->appid, appid)) {
            if(--slot->count == 0) *slot = (WeaveActiveCallback){0};
            weave->callbacks_active--;
            found = true;
            break;
        }
    }
    furi_check(found);
    furi_mutex_release(weave->mutex);
}

/* appid scopes even NULL/reused contexts to the submitting application.
 * Keep a dispatched request until its reply/timeout, so a late OPEN success
 * can still be closed remotely without calling into an unloaded FAP. */
static bool owner_matches(const char* owner, void* value, const char* appid,
                          void* context, bool all) {
    return !strcmp(owner, appid) && (all || value == context);
}
static void detach_locked(Weave* weave, const char* appid, void* context, bool all) {
    size_t kept = 0;
    for(size_t i = 0; i < weave->queue_count; i++) {
        WeaveOperation* op = &weave->queue[i];
        if(owner_matches(op->appid, op->context, appid, context, all)) {
            if(!op->dispatched) continue;
            op->callback = NULL;
            op->context = NULL;
            op->appid[0] = 0;
            op->detached = true;
        }
        if(kept != i) weave->queue[kept] = *op;
        kept++;
    }
    if(weave->queue) {
        for(size_t i = kept; i < WEAVE_QUEUE_MAX; i++)
            memset(&weave->queue[i], 0, sizeof(WeaveOperation));
    }
    weave->queue_count = kept;
    for(size_t i = 0; i < COUNT_OF(weave->sessions); i++) {
        WeaveTrackedSession* session = &weave->sessions[i];
        if(session->id && owner_matches(session->appid, session->owner, appid, context, all)) {
            /* OPEN admission reserves one slot for every live/pending socket. */
            furi_check(weave->closing_count < COUNT_OF(weave->closing_sessions));
            WeaveTrackedSession* closing = &weave->closing_sessions[weave->closing_count++];
            *closing = *session;
            closing->owner = NULL;
            closing->appid[0] = 0;
            *session = (WeaveTrackedSession){0};
        }
    }
    weave_flush_cleanup_locked(weave);
    weave_queue_release_if_idle_locked(weave);
    for(size_t i = 0; i < COUNT_OF(weave->listeners); i++)
        if(owner_matches(weave->listeners[i].appid, weave->listeners[i].context, appid, context, all))
            weave->listeners[i] = (WeaveTransportListener){0};
    for(size_t i = 0; i < COUNT_OF(weave->socket_listeners); i++)
        if(owner_matches(weave->socket_listeners[i].appid, weave->socket_listeners[i].context, appid, context, all))
            weave->socket_listeners[i] = (WeaveSocketEventListener){0};
}
static bool wait_owner(Weave* weave, const char* appid, void* context, bool all, uint32_t timeout_ms) {
    const uint32_t start = furi_get_tick();
    for(;;) {
        furi_mutex_acquire(weave->mutex, FuriWaitForever);
        bool idle = true;
        for(size_t i = 0; i < COUNT_OF(weave->callbacks_by_context); i++) {
            const WeaveActiveCallback* slot = &weave->callbacks_by_context[i];
            if(slot->count && owner_matches(slot->appid, slot->context, appid, context, all)) {
                idle = false; break;
            }
        }
        furi_mutex_release(weave->mutex);
        if(idle) return true;
        if((uint32_t)(furi_get_tick() - start) >= furi_ms_to_ticks(timeout_ms)) return false;
        furi_delay_ms(1);
    }
}
bool weave_context_release(Weave* weave, void* context, uint32_t timeout_ms) {
    const char* appid = weave_caller_appid();
    if(!weave || !context || !appid) return false;
    furi_mutex_acquire(weave->mutex, FuriWaitForever);
    detach_locked(weave, appid, context, false);
    furi_mutex_release(weave->mutex);
    return wait_owner(weave, appid, context, false, timeout_ms);
}
bool weave_network_release_owner(Weave* weave, const char* appid, uint32_t timeout_ms) {
    if(!weave || !appid || !*appid || strlen(appid)>=WEAVE_OWNER_SIZE) return false;
    furi_mutex_acquire(weave->mutex, FuriWaitForever);
    if(weave->draining_app[0] && strcmp(weave->draining_app, appid)) {
        furi_mutex_release(weave->mutex); return false;
    }
    strcpy(weave->draining_app, appid);
    detach_locked(weave, appid, NULL, true);
    furi_mutex_release(weave->mutex);
    return wait_owner(weave, appid, NULL, true, timeout_ms);
}
void weave_network_finish_owner(Weave* weave, const char* appid) {
    furi_mutex_acquire(weave->mutex, FuriWaitForever);
    if(!strcmp(weave->draining_app, appid)) weave->draining_app[0] = 0;
    furi_mutex_release(weave->mutex);
}

static bool safe_field(const char* value, size_t max) {
    if(!value) return false;
    size_t n = strnlen(value, max);
    if(!n || n >= max) return false;
    for(size_t i = 0; i < n; ++i)
        if((unsigned char)value[i] <= 0x20 || (unsigned char)value[i] >= 0x7f || value[i] == '|') return false;
    return true;
}
static bool http_url(const char* url) {
    return safe_field(url, WEAVE_URL_MAX) &&
        ((!strncmp(url, "https://", 8) && strlen(url) > 8) ||
         (!strncmp(url, "http://", 7) && strlen(url) > 7));
}
static bool http_method(const char* method) {
    return method && (!strcmp(method, "GET") || !strcmp(method, "POST") ||
        !strcmp(method, "PUT") || !strcmp(method, "PATCH") ||
        !strcmp(method, "DELETE") || !strcmp(method, "HEAD"));
}
/* Remove the completed request and advance the bounded FIFO. */
void weave_reset(Weave* weave) {
    if(!weave->queue_count) return;
    for(size_t i = 1; i < weave->queue_count; i++)
        weave->queue[i - 1] = weave->queue[i];
    weave->queue_count--;
    memset(&weave->queue[weave->queue_count], 0, sizeof(WeaveOperation));
    weave_flush_cleanup_locked(weave);
    weave_queue_release_if_idle_locked(weave);
}
bool weave_transport_subscribe(Weave* weave, WeaveTransportCallback cb, void* ctx) {
    const char* appid = weave_caller_appid();
    if(!weave || !cb || !appid) return false;
    furi_mutex_acquire(weave->mutex, FuriWaitForever);
    if(!strcmp(weave->draining_app, appid)) {
        furi_mutex_release(weave->mutex); return false;
    }
    for(size_t i = 0; i < COUNT_OF(weave->listeners); i++) {
        if(weave->listeners[i].callback == cb && weave->listeners[i].context == ctx && !strcmp(weave->listeners[i].appid, appid)) {
            furi_mutex_release(weave->mutex);
            return true;
        }
    }
    for(size_t i = 0; i < COUNT_OF(weave->listeners); i++) {
        if(!weave->listeners[i].callback) {
            weave->listeners[i] = (WeaveTransportListener){.callback=cb,.context=ctx};
            strcpy(weave->listeners[i].appid, appid);
            furi_mutex_release(weave->mutex);
            return true;
        }
    }
    furi_mutex_release(weave->mutex);
    return false;
}
void weave_transport_unsubscribe(Weave* weave, WeaveTransportCallback cb, void* ctx) {
    const char* appid = weave_caller_appid();
    if(!weave || !cb || !appid) return;
    furi_mutex_acquire(weave->mutex, FuriWaitForever);
    for(size_t i = 0; i < COUNT_OF(weave->listeners); i++) {
        if(weave->listeners[i].callback == cb && weave->listeners[i].context == ctx && !strcmp(weave->listeners[i].appid, appid))
            weave->listeners[i] = (WeaveTransportListener){0};
    }
    furi_mutex_release(weave->mutex);
}
WeaveTransport weave_get_transport(Weave* weave) {
    furi_check(weave);
    furi_mutex_acquire(weave->mutex, FuriWaitForever);
    WeaveTransport transport = weave->transport;
    furi_mutex_release(weave->mutex);
    return transport;
}
bool weave_socket_subscribe_events(Weave* weave, WeaveSocketEventCallback cb, void* ctx) {
    const char* appid = weave_caller_appid();
    if(!weave || !cb || !appid) return false;
    furi_mutex_acquire(weave->mutex, FuriWaitForever);
    if(!strcmp(weave->draining_app, appid)) {
        furi_mutex_release(weave->mutex); return false;
    }
    for(size_t i = 0; i < COUNT_OF(weave->socket_listeners); i++) {
        if(weave->socket_listeners[i].callback == cb &&
           weave->socket_listeners[i].context == ctx && !strcmp(weave->socket_listeners[i].appid, appid)) {
            furi_mutex_release(weave->mutex);
            return true;
        }
    }
    for(size_t i = 0; i < COUNT_OF(weave->socket_listeners); i++) {
        if(!weave->socket_listeners[i].callback) {
            weave->socket_listeners[i] = (WeaveSocketEventListener){.callback=cb,.context=ctx};
            strcpy(weave->socket_listeners[i].appid, appid);
            furi_mutex_release(weave->mutex);
            return true;
        }
    }
    furi_mutex_release(weave->mutex);
    return false;
}
void weave_socket_unsubscribe_events(Weave* weave, WeaveSocketEventCallback cb, void* ctx) {
    const char* appid = weave_caller_appid();
    if(!weave || !cb || !appid) return;
    furi_mutex_acquire(weave->mutex, FuriWaitForever);
    for(size_t i = 0; i < COUNT_OF(weave->socket_listeners); i++)
        if(weave->socket_listeners[i].callback == cb &&
           weave->socket_listeners[i].context == ctx && !strcmp(weave->socket_listeners[i].appid, appid))
            weave->socket_listeners[i] = (WeaveSocketEventListener){0};
    furi_mutex_release(weave->mutex);
}
static WeaveStatus submit_ex(Weave* weave, const char* verb, const char* target,
    const uint8_t* data, size_t size, const char* file_path, WeaveCallback cb, void* ctx,
    uint32_t* out_id) {
    if(!weave || !cb || !safe_field(verb, sizeof(((WeaveRequest*)0)->method)) ||
       !safe_field(target, WEAVE_URL_MAX) || size > WEAVE_RESPONSE_MAX || (size && !data))
        return WeaveStatusInvalid;
    /* Permission check is outside the queue mutex: user consent is blocking. */
    const bool socket = !strncmp(verb, "TCP_", 4) || !strncmp(verb, "UDP_", 4) ||
                        !strncmp(verb, "WS_", 3);
#ifndef WEAVE_RESTRICTED_FAP
    const bool input = !strcmp(verb, "INPUT");
#else
    const bool input = false;
#endif
    const WeavePermission permission = input ? WeavePermissionRemoteInput :
        file_path ? WeavePermissionUpload : socket ? WeavePermissionSocket : WeavePermissionHttp;
    const char* appid = weave_caller_appid();
    if(!appid || !weave_permission_check(permission)) return WeaveStatusDenied;
    furi_mutex_acquire(weave->mutex, FuriWaitForever);
    WeaveStatus status = WeaveStatusOk;
    if(!strcmp(weave->draining_app, appid)) status = WeaveStatusDenied;
    else if(weave->transport == WeaveTransportNone) status = WeaveStatusOffline;
    else if(weave->queue_count >= WEAVE_QUEUE_MAX) status = WeaveStatusBusy;
    else {
        /* Socket operations are scoped to their creator's callback context.
         * There is no separate-process memory protection on Flipper. */
        const bool is_socket = !strncmp(verb, "TCP_", 4) ||
                               !strncmp(verb, "UDP_", 4) ||
                               !strncmp(verb, "WS_", 3);
        if(is_socket && strstr(verb,"_OPEN")) {
            size_t reserved = weave->closing_count;
            for(size_t i=0; i<COUNT_OF(weave->sessions); i++) reserved += weave->sessions[i].id != 0;
            for(size_t i=0; i<weave->queue_count; i++)
                reserved += strstr(weave->queue[i].request.method,"_OPEN") != NULL;
            if(reserved >= WEAVE_TRACKED_SESSIONS) status = WeaveStatusBusy;
        } else if(is_socket) {
            const unsigned long id = strtoul(target, NULL, 10);
            bool owned = false;
            for(size_t i = 0; i < COUNT_OF(weave->sessions); i++) {
                const WeaveTrackedSession* session = &weave->sessions[i];
                const char* kind = session->type == WeaveSocketTcp ? "TCP_" :
                                   session->type == WeaveSocketUdp ? "UDP_" : "WS_";
                if(session->id == id && !strncmp(verb, kind, strlen(kind)) &&
                   session->owner == ctx && !strcmp(session->appid, appid)) { owned = true; break; }
            }
            if(!owned) status = WeaveStatusDenied;
        }
        if(status == WeaveStatusOk && !weave_queue_reserve_locked(weave))
            status = WeaveStatusBusy;
        if(status == WeaveStatusOk) {
            if(++weave->next_id == 0) ++weave->next_id;
            WeaveOperation* op = &weave->queue[weave->queue_count++];
            memset(op,0,sizeof(*op));
            op->request.id = weave->next_id;
            if(out_id) *out_id = op->request.id;
            strcpy(op->request.method, verb);
            strcpy(op->request.target, target);
            if(size) memcpy(op->request.body, data, size);
            op->request.body_size = (uint16_t)size;
            if(file_path) strcpy(op->request.file_path, file_path);
            op->callback = cb;
            op->context = ctx;
            strcpy(op->appid, appid);
        }
    }
    furi_mutex_release(weave->mutex);
    return status;
}
static WeaveStatus submit(Weave* weave, const char* verb, const char* target,
    const uint8_t* data, size_t size, const char* file_path, WeaveCallback cb, void* ctx) {
    return submit_ex(weave, verb, target, data, size, file_path, cb, ctx, NULL);
}
WeaveStatus weave_http_request(Weave* w, const char* method, const char* url,
    const uint8_t* body, size_t length, WeaveCallback cb, void* ctx) {
    if(!http_method(method) || !http_url(url)) return WeaveStatusInvalid;
    if((!strcmp(method, "GET") || !strcmp(method, "HEAD")) && length)
        return WeaveStatusInvalid;
    if(length > WEAVE_RESPONSE_MAX) return WeaveStatusTooLarge;
    return submit(w, method, url, body, length, NULL, cb, ctx);
}
WeaveStatus weave_http_get(Weave* w, const char* url, WeaveCallback cb, void* ctx) {
    return weave_http_request(w, "GET", url, NULL, 0, cb, ctx);
}
/* SD paths an app may upload: not the Weave mailbox folder, not another app's
 * data, no dot segments (FAT is case-insensitive, so compare accordingly). */
static bool upload_path_ok(const char* path) {
    const size_t n = strlen(path);
    if(n < 6 || strncmp(path, "/ext/", 5) || path[n-1] == '/' || strstr(path, "/../") ||
       strstr(path, "/./") || strstr(path, "//") || (n >= 3 && !strcmp(path + n - 3, "/..")) ||
       !strcmp(path + n - 2, "/.")) return false;
    if(!strncasecmp(path + 5, ".weave", 6) && (!path[11] || path[11] == '/')) return false;
    static const char data[] = "apps_data/";
    if(!strncasecmp(path + 5, data, sizeof(data) - 1)) {
        const char* appid = weave_caller_appid();
        const size_t id = appid ? strlen(appid) : 0;
        if(!id || strncasecmp(path + 5 + sizeof(data) - 1, appid, id) ||
           path[5 + sizeof(data) - 1 + id] != '/') return false;
    }
    return true;
}
WeaveStatus weave_http_upload_file(Weave* w, const char* method, const char* url,
    const char* sd_path, WeaveCallback cb, void* ctx) {
    if(!http_method(method) || !strcmp(method, "GET") || !strcmp(method, "HEAD") ||
       !http_url(url) || !safe_field(sd_path, WEAVE_URL_MAX) ||
       !upload_path_ok(sd_path)) return WeaveStatusInvalid;
    return submit(w, method, url, NULL, 0, sd_path, cb, ctx);
}
/* HTTPX payload: "HX1" + method length + method + header count +
 * (name length, 16-bit value length, name, value)* + raw entity bytes.
 * The metadata remains in a bounded 512-byte frame; file uploads append
 * their content from the SD directly without retaining it in SRAM.
 */
static bool http_header_name(const char* name, size_t* len) {
    if(!name) return false;
    size_t n = strnlen(name, 65);
    if(!n || n > 64) return false;
    for(size_t i = 0; i < n; i++) {
        const char c = name[i];
        if(!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
             (c >= '0' && c <= '9') || c == '-')) return false;
    }
    const char* forbidden[] = {"Host", "Content-Length", "Connection", "Transfer-Encoding",
        "Upgrade", "Keep-Alive", "TE", "Trailer", "Proxy-Authorization", "Proxy-Connection"};
    for(size_t i = 0; i < COUNT_OF(forbidden); i++)
        if(!strcasecmp(name, forbidden[i])) return false;
    *len = n;
    return true;
}
static WeaveStatus httpx_pack(const char* method, const WeaveHttpHeader* headers,
    size_t count, const uint8_t* body, size_t size, uint8_t* out, size_t* encoded) {
    if(!http_method(method) || count > WEAVE_HTTP_HEADERS_MAX || (count && !headers) ||
       (size && !body)) return WeaveStatusInvalid;
    const size_t ml = strlen(method);
    size_t pos = 0;
    memcpy(out, "HX1", 3);
    pos = 3;
    out[pos++] = (uint8_t)ml;
    memcpy(out + pos, method, ml);
    pos += ml;
    out[pos++] = (uint8_t)count;
    for(size_t i = 0; i < count; i++) {
        size_t nl = 0;
        if(!http_header_name(headers[i].name, &nl) || !headers[i].value)
            return WeaveStatusInvalid;
        for(size_t j = 0; j < i; j++) {
            if(!strcasecmp(headers[j].name, headers[i].name)) return WeaveStatusInvalid;
        }
        size_t vl = strnlen(headers[i].value, 257);
        if(vl > 256) return WeaveStatusTooLarge;
        for(size_t j = 0; j < vl; j++)
            if((unsigned char)headers[i].value[j] < 0x20 ||
               (unsigned char)headers[i].value[j] > 0x7e) return WeaveStatusInvalid;
        if(pos + nl + vl + 3 > WEAVE_RESPONSE_MAX) return WeaveStatusTooLarge;
        out[pos++] = (uint8_t)nl;
        out[pos++] = (uint8_t)(vl & 255);
        out[pos++] = (uint8_t)(vl >> 8);
        memcpy(out + pos, headers[i].name, nl);
        pos += nl;
        memcpy(out + pos, headers[i].value, vl);
        pos += vl;
    }
    if(size > WEAVE_RESPONSE_MAX - pos) return WeaveStatusTooLarge;
    if(size) memcpy(out + pos, body, size);
    *encoded = pos + size;
    return WeaveStatusOk;
}
WeaveStatus weave_http_request_ex(Weave* w, const char* method, const char* url,
    const WeaveHttpHeader* headers, size_t header_count,
    const uint8_t* body, size_t length, WeaveCallback cb, void* ctx) {
    if(!http_url(url) || strncmp(url,"https://",8)) return WeaveStatusInvalid;
    if((!strcmp(method ? method : "", "GET") || !strcmp(method ? method : "", "HEAD")) && length)
        return WeaveStatusInvalid;
    uint8_t bytes[WEAVE_RESPONSE_MAX];
    size_t total = 0;
    WeaveStatus status = httpx_pack(method, headers, header_count, body, length, bytes, &total);
    if(status != WeaveStatusOk) return status;
    return submit(w, "HTTPX", url, bytes, total, NULL, cb, ctx);
}
WeaveStatus weave_http_upload_file_ex(Weave* w, const char* method, const char* url,
    const WeaveHttpHeader* headers, size_t header_count,
    const char* sd_path, WeaveCallback cb, void* ctx) {
    if(!http_url(url) || strncmp(url,"https://",8) || !http_method(method) ||
       !strcmp(method,"GET") || !strcmp(method,"HEAD") ||
       !safe_field(sd_path, WEAVE_URL_MAX) || !upload_path_ok(sd_path)) return WeaveStatusInvalid;
    uint8_t bytes[WEAVE_RESPONSE_MAX];
    size_t total = 0;
    WeaveStatus status = httpx_pack(method,headers,header_count,NULL,0,bytes,&total);
    if(status != WeaveStatusOk) return status;
    return submit(w, "HTTPX", url, bytes, total, sd_path, cb, ctx);
}
static const char* socket_verb(WeaveSocketType type, const char* action) {
    if(type == WeaveSocketTcp) {
        if(!strcmp(action,"OPEN")) return "TCP_OPEN";
        if(!strcmp(action,"SEND")) return "TCP_SEND";
        if(!strcmp(action,"RECV")) return "TCP_RECV";
        if(!strcmp(action,"WATCH")) return "TCP_WATCH";
        if(!strcmp(action,"CLOSE")) return "TCP_CLOSE";
        return NULL;
    }
    if(type == WeaveSocketUdp) {
        if(!strcmp(action,"OPEN")) return "UDP_OPEN";
        if(!strcmp(action,"SEND")) return "UDP_SEND";
        if(!strcmp(action,"RECV")) return "UDP_RECV";
        if(!strcmp(action,"WATCH")) return "UDP_WATCH";
        if(!strcmp(action,"CLOSE")) return "UDP_CLOSE";
        return NULL;
    }
    if(type == WeaveSocketWebSocket) {
        if(!strcmp(action,"OPEN")) return "WS_OPEN";
        if(!strcmp(action,"SEND")) return "WS_SEND";
        if(!strcmp(action,"RECV")) return "WS_RECV";
        if(!strcmp(action,"WATCH")) return "WS_WATCH";
        if(!strcmp(action,"CLOSE")) return "WS_CLOSE";
        return NULL;
    }
    return NULL;
}
WeaveStatus weave_socket_open(Weave* w, WeaveSocketType type, const char* host,
    uint16_t port, WeaveCallback cb, void* ctx) {
    const char* verb = socket_verb(type, "OPEN");
    if(!verb || !safe_field(host, WEAVE_URL_MAX)) return WeaveStatusInvalid;
    if(type == WeaveSocketWebSocket) {
        if(strncmp(host, "wss://", 6) && strncmp(host, "ws://", 5)) return WeaveStatusInvalid;
        return submit(w, verb, host, NULL, 0, NULL, cb, ctx);
    }
    /* TCP/UDP accept hostnames, IPv4, or IPv6 literals. IPv6 literals are
     * framed as [address]:port on WN2, without changing its protocol version.
     * The companion performs full IP syntax validation before connecting. */
    const bool ipv6 = strchr(host, ':') != NULL;
    if(!port || strchr(host, '/') || strchr(host, '[') || strchr(host, ']') ||
       strchr(host, '%') || strlen(host) > WEAVE_URL_MAX - (ipv6 ? 10 : 8))
        return WeaveStatusInvalid;
    if(ipv6) {
        for(const char* p = host; *p; p++)
            if(!(isxdigit((unsigned char)*p) || *p == ':' || *p == '.'))
                return WeaveStatusInvalid;
    }
    char target[WEAVE_URL_MAX];
    snprintf(target, sizeof(target), ipv6 ? "[%s]:%u" : "%s:%u", host, port);
    return submit(w, verb, target, NULL, 0, NULL, cb, ctx);
}
static WeaveStatus socket_op(Weave* w, WeaveSocketType type, const char* action,
    uint16_t session, const uint8_t* bytes, size_t length, WeaveCallback cb, void* ctx) {
    const char* verb = socket_verb(type, action);
    if(!verb || !session) return WeaveStatusInvalid;
    if(length > WEAVE_RESPONSE_MAX) return WeaveStatusTooLarge;
    char target[8];
    snprintf(target, sizeof(target), "%u", session);
    return submit(w, verb, target, bytes, length, NULL, cb, ctx);
}
WeaveStatus weave_socket_send(Weave* w, WeaveSocketType type, uint16_t session,
    const uint8_t* bytes, size_t length, WeaveCallback cb, void* ctx) {
    return socket_op(w, type, "SEND", session, bytes, length, cb, ctx);
}
WeaveStatus weave_socket_receive(Weave* w, WeaveSocketType type,
    uint16_t session, WeaveCallback cb, void* ctx) {
    return socket_op(w, type, "RECV", session, NULL, 0, cb, ctx);
}
WeaveStatus weave_socket_close(Weave* w, WeaveSocketType type,
    uint16_t session, WeaveCallback cb, void* ctx) {
    return socket_op(w, type, "CLOSE", session, NULL, 0, cb, ctx);
}

WeaveStatus weave_socket_watch(Weave* w, WeaveSocketType type,
    uint16_t session, bool enabled, WeaveCallback cb, void* ctx) {
    const uint8_t mode = enabled ? 1 : 0;
    return socket_op(w,type,"WATCH",session,&mode,1,cb,ctx);
}

#ifndef WEAVE_RESTRICTED_FAP
/* Remote input. One request at a time; the X25519 secret lives only in this slot
 * and is wiped as soon as the reply (or an error) is delivered or the request
 * disappears from the queue. Reply: version 1, companion public key (32),
 * nonce (12), AES-256-GCM ciphertext, tag (16). */
#define INPUT_HEAD (1U + 32U + 12U)
static struct {
    uint32_t id;
    WeaveCallback callback;
    uint8_t secret[32], pub[32], max;
    bool busy;
} input_slot;
static bool input_open(const WeaveResponse* r, uint8_t* plain, size_t* length) {
    static const uint8_t info[] = "Weave remote input v1";
    uint8_t shared[32], key[32], salt[64], aad[39];
    const uint8_t zero[32] = {0};
    bool ok = r->data && !r->more && !r->offset && r->size == r->total &&
        r->size > INPUT_HEAD + 16U && r->size <= INPUT_HEAD + WEAVE_INPUT_MAX + 16U &&
        r->data[0] == 1 && r->size - INPUT_HEAD - 16U <= input_slot.max &&
        weave_security_ecdh(WeaveCurveX25519, input_slot.secret, 32, r->data + 1, 32, shared, 32) &&
        !weave_security_equal(shared, zero, 32);
    if(ok) {
        memcpy(salt, input_slot.pub, 32);
        memcpy(salt + 32, r->data + 1, 32);
        memcpy(aad, "WI1", 3);
        for(size_t i = 0; i < 4; i++) aad[3 + i] = (uint8_t)(r->id >> (8 * i));
        memcpy(aad + 7, input_slot.pub, 32);
        *length = r->size - INPUT_HEAD - 16U;
        ok = weave_security_hkdf_sha256(shared, 32, salt, 64, info, sizeof(info) - 1, key, 32) &&
            weave_security_aead_decrypt(key, r->data + 33, aad, sizeof(aad), r->data + INPUT_HEAD,
                *length, r->data + r->size - 16U, plain);
    }
    weave_security_wipe(shared, sizeof(shared));
    weave_security_wipe(key, sizeof(key));
    return ok;
}
static void input_reply(const WeaveResponse* r, void* ctx) {
    if(!r || !input_slot.busy || r->id != input_slot.id) return;
    const WeaveCallback cb = input_slot.callback;
    uint8_t plain[WEAVE_INPUT_MAX];
    size_t length = 0;
    WeaveResponse out = *r;
    out.data = NULL; out.size = out.offset = out.total = 0; out.more = false;
    if(r->status == WeaveStatusOk) {
        if(input_open(r, plain, &length)) { out.data = plain; out.size = out.total = length; }
        else out.status = WeaveStatusRemoteError;
    }
    weave_security_wipe(&input_slot, sizeof(input_slot));
    cb(&out, ctx);
    weave_security_wipe(plain, sizeof(plain));
}
WeaveStatus weave_input_request(Weave* weave, const char* prompt, WeaveInputKind kind,
    size_t max_length, WeaveCallback cb, void* ctx) {
    const char* appid = weave_caller_appid();
    const size_t plen = prompt ? strnlen(prompt, WEAVE_INPUT_PROMPT_MAX + 1) : 0;
    if(!weave || !cb || !appid || !plen || plen > WEAVE_INPUT_PROMPT_MAX ||
       (kind != WeaveInputText && kind != WeaveInputSecret) ||
       !max_length || max_length > WEAVE_INPUT_MAX) return WeaveStatusInvalid;
    for(size_t i = 0; i < plen; i++)
        if((unsigned char)prompt[i] < 0x20 || (unsigned char)prompt[i] > 0x7e) return WeaveStatusInvalid;
    furi_mutex_acquire(weave->mutex, FuriWaitForever);
    bool pending = false;
    for(size_t i = 0; input_slot.busy && i < weave->queue_count; i++)
        pending |= weave->queue[i].request.id == input_slot.id;
    if(input_slot.busy && !pending) weave_security_wipe(&input_slot, sizeof(input_slot));
    const bool free_slot = !input_slot.busy;
    if(free_slot) input_slot.busy = true;
    furi_mutex_release(weave->mutex);
    if(!free_slot) return WeaveStatusBusy;
    uint8_t body[3 + 32 + 1 + 63 + WEAVE_INPUT_PROMPT_MAX];
    const size_t alen = strlen(appid);
    WeaveStatus status = WeaveStatusInvalid;
    if(weave_security_ec_generate(WeaveCurveX25519, input_slot.secret, 32, input_slot.pub, 32)) {
        size_t n = 0;
        body[n++] = 1; body[n++] = (uint8_t)kind; body[n++] = (uint8_t)max_length;
        memcpy(body + n, input_slot.pub, 32); n += 32;
        body[n++] = (uint8_t)alen; memcpy(body + n, appid, alen); n += alen;
        memcpy(body + n, prompt, plen); n += plen;
        input_slot.max = (uint8_t)max_length;
        input_slot.callback = cb;
        status = submit_ex(weave, "INPUT", "input", body, n, NULL, input_reply, ctx, &input_slot.id);
    }
    if(status != WeaveStatusOk) weave_security_wipe(&input_slot, sizeof(input_slot));
    return status;
}
#else
/* The restricted MPU profile has no spare flash for this API: it always
 * answers Invalid there, so apps must keep their own keyboard. */
WeaveStatus weave_input_request(Weave* weave, const char* prompt, WeaveInputKind kind,
    size_t max_length, WeaveCallback cb, void* ctx) {
    (void)weave; (void)prompt; (void)kind; (void)max_length; (void)cb; (void)ctx;
    return WeaveStatusInvalid;
}
#endif
