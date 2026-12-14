#pragma once
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Flags mode accès */
typedef enum {
    FSAM_READ = (1 << 0), /* Accès lecture */
    FSAM_WRITE = (1 << 1), /* Accès écriture */
    FSAM_READ_WRITE = FSAM_READ | FSAM_WRITE, /* Accès lecture/écriture */
} FS_AccessMode;

/** Flags mode ouverture */
typedef enum {
    FSOM_OPEN_EXISTING = 1, /**< Ouvre fichier, échoue si absent */
    FSOM_OPEN_ALWAYS = 2, /* Créer fichier si absent */
    FSOM_OPEN_APPEND = 4, /* Créer si absent, curseur initial à EOF */
    FSOM_CREATE_NEW = 8, /* Création échoue si fichier existant */
    FSOM_CREATE_ALWAYS = 16, /* Fichier existant tronqué à zéro */
} FS_OpenMode;

/** Énumération erreurs API */
typedef enum {
    FSE_OK,
    FSE_NOT_READY, /* FS indisponible */
    FSE_EXIST, /**< Fichier/dossier existe déjà */
    FSE_NOT_EXIST, /* Fichier/dossier absent */
    FSE_INVALID_PARAMETER, /**< Paramètre API invalide */
    FSE_DENIED, /**< Accès refusé */
    FSE_INVALID_NAME, /**< Nom/chemin invalide */
    FSE_INTERNAL, /**< Erreur interne */
    FSE_NOT_IMPLEMENTED, /* Fonction non implémentée */
    FSE_ALREADY_OPEN, /**< Fichier/dossier déjà ouvert */
} FS_Error;

/** Flags FileInfo */
typedef enum {
    FSF_DIRECTORY = (1 << 0), /**< Dossier */
} FS_Flags;

typedef struct File File;

typedef struct {
    uint8_t flags; /* Flags issus de FS_Flags */
    uint64_t size; /**< Taille fichier */
} FileInfo;

const char* filesystem_api_error_get_desc(FS_Error error_id);

bool file_info_is_dir(const FileInfo* file_info);

#ifdef __cplusplus
}
#endif
