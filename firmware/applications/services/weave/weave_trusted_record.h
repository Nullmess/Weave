#pragma once
#include "weave_hardware_policy.h"

/* Coordinateur privilégié, 2 slots durables par scope, appels sérialisés, pas de legacy */
typedef struct {
    void* context;
    bool (*read)(void*, const uint8_t scope[32], unsigned slot,
                 uint8_t* out, size_t capacity, size_t* size);
    bool (*write_durable)(void*, const uint8_t scope[32], unsigned slot,
                          const uint8_t* data, size_t size);
    bool (*hash)(const uint8_t* data, size_t size, uint8_t digest[32]);
} WeaveTrustedSlots;

/* En échec, sortie effacée et taille 0, ancre vers stockage corrompu = erreur */
WeaveTrustResult weave_trusted_record_read(const WeaveTrustBackend*, const WeaveTrustedSlots*,
    const uint8_t scope[32], uint8_t* out, size_t capacity, size_t* size);

/* scratch sans chevauchement, tient current et candidat, toujours effacé */
WeaveTrustResult weave_trusted_record_commit(const WeaveTrustBackend*, const WeaveTrustedSlots*,
    const uint8_t scope[32], const WeaveTrustAnchor* candidate, const uint8_t* data, size_t size,
    uint8_t* scratch, size_t capacity);
