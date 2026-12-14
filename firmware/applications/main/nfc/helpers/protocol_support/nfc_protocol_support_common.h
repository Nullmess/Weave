/** Définitions communes support protocole app */
#pragma once

typedef enum {
    NfcProtocolFeatureNone = 0,
    NfcProtocolFeatureEmulateUid = 1UL << 0,
    NfcProtocolFeatureEmulateFull = 1UL << 1,
    NfcProtocolFeatureEditUid = 1UL << 2,
    NfcProtocolFeatureMoreInfo = 1UL << 3,
    NfcProtocolFeatureWrite = 1UL << 4,
} NfcProtocolFeature;

typedef enum {
    NfcProtocolSupportSceneInfo, /**< Affiche infos générales carte */
    NfcProtocolSupportSceneMoreInfo, /**< Affiche infos carte détaillées */
    NfcProtocolSupportSceneRead,
    NfcProtocolSupportSceneReadMenu,
    NfcProtocolSupportSceneReadSuccess,
    NfcProtocolSupportSceneSavedMenu,
    NfcProtocolSupportSceneSaveName,
    NfcProtocolSupportSceneEmulate,
    NfcProtocolSupportSceneWrite,
    NfcProtocolSupportSceneRpc, /* Affiché en mode RPC */

    NfcProtocolSupportSceneCount, /* Nb total de scènes, usage interne */
} NfcProtocolSupportScene;
