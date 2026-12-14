#pragma once
#include "weave_boot_policy.h"
#include "weave_boot_layout.h"

/* Appeler après authentification de la table contre la génération OTP */
bool weave_boot_installed_matches(const WeaveBootTable*, const uint8_t*, size_t available);
bool weave_boot_recovery_matches(const WeaveBootTable*, const uint8_t*, size_t length);

/* Encode une page du slot table ; commit après validation */
bool weave_boot_encode_table_page(const WeaveBootTable*, size_t offset, uint8_t* page);
