#ifndef WEAVE_I_H
#define WEAVE_I_H
#include "weave.h"
#include <furi.h>

typedef struct {
    uint32_t id;
    char method[16]; /* Méthode HTTP ou opération socket */
    char target[WEAVE_URL_MAX];
    uint8_t body[WEAVE_RESPONSE_MAX];
    uint16_t body_size;
    char file_path[WEAVE_URL_MAX]; /* Source upload /ext/ optionnelle */
} WeaveRequest;

#define WEAVE_OWNER_SIZE 64
typedef struct {
    WeaveRequest request;
    WeaveCallback callback;
    void* context;
    bool dispatched;
    bool detached; /* Opération en vol gardée seulement pour nettoyage distant */
    char appid[WEAVE_OWNER_SIZE];
} WeaveOperation;
typedef struct {
    WeaveTransportCallback callback;
    void* context;
    char appid[WEAVE_OWNER_SIZE];
} WeaveTransportListener;
typedef struct {
    WeaveSocketEventCallback callback;
    void* context;
    char appid[WEAVE_OWNER_SIZE];
} WeaveSocketEventListener;
/* Sessions companion éphémères, scoped au contexte FAP ouvrant, filtre sans être un sandbox */
typedef struct {
    void* context;
    uint16_t count;
    char appid[WEAVE_OWNER_SIZE];
} WeaveActiveCallback;
typedef struct {
    uint16_t id;
    WeaveSocketType type;
    void* owner;
    bool watched;
    char appid[WEAVE_OWNER_SIZE];
} WeaveTrackedSession;
#define WEAVE_TRACKED_SESSIONS 8
struct Weave {
    FuriMutex* mutex;
    WeaveTransport transport;
    /* Buffer requête réseau hors RAM au repos, NFC doit précharger sans FIFO 5 KiB permanente */
    WeaveOperation* queue;
    uint8_t queue_count;
    WeaveTransportListener listeners[4];
    WeaveSocketEventListener socket_listeners[4];
    WeaveTrackedSession sessions[WEAVE_TRACKED_SESSIONS];
    WeaveTrackedSession closing_sessions[WEAVE_TRACKED_SESSIONS];
    uint8_t closing_count;
    char draining_app[WEAVE_OWNER_SIZE]; /* Loader possède l'unique chemin de déchargement FAP */
    uint32_t next_id;
    uint32_t callbacks_active; /* Total callbacks actifs (diagnostic) */
    /* Max 4 replies en file, 4 transport, 4 listeners socket */
    WeaveActiveCallback callbacks_by_context[12];
};

void weave_reset(Weave* weave);
/* Helpers internes, appeler seulement sous weave->mutex */
bool weave_queue_reserve_locked(Weave* weave);
void weave_queue_release_if_idle_locked(Weave* weave);
void weave_callback_started_locked(Weave* weave, void* context, const char* appid);
void weave_callback_finished(Weave* weave, void* context, const char* appid);
void weave_flush_cleanup_locked(Weave* weave);
void weave_gateway_attach(Weave* weave, WeaveTransport transport);
bool weave_gateway_poll(Weave* weave, WeaveRequest* request);
bool weave_gateway_active(Weave* weave, uint32_t id);
/* True si owner a relâché la requête pendant le vol */
bool weave_gateway_detached(Weave* weave, uint32_t id);
void weave_gateway_socket_event(Weave* weave, const WeaveSocketEvent* event);
bool weave_gateway_reply(Weave* weave, const WeaveResponse* response);
#endif
