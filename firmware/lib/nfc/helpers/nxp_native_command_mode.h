#pragma once

typedef enum {
    NxpNativeCommandModePlain, /**< Commandes natives en clair */
    NxpNativeCommandModeIsoWrapped, /**< Commandes ISO 7816 wrapped */

    NxpNativeCommandModeMAX,
} NxpNativeCommandMode;
