#pragma once

typedef enum {
    RpcAppSystemErrorCodeNone,
    RpcAppSystemErrorCodeParseFile, /* Parsing/structure/params invalides, détails via debug */
    RpcAppSystemErrorCodeRegionLock, /* Fonction interdite par région */
    RpcAppSystemErrorCodeInternalParse, /* Params protocole invalides ou données non supportées */
} RpcAppSystemErrorCode;
