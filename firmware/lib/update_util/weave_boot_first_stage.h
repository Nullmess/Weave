#pragma once
#include "weave_boot_policy.h"
#include "weave_boot_layout.h"

/* Call only after authenticating the exact table against the committed OTP
 * generation. These helpers do not read hardware or grant trust themselves. */
bool weave_boot_installed_matches(const WeaveBootTable*, const uint8_t*, size_t available);
bool weave_boot_recovery_matches(const WeaveBootTable*, const uint8_t*, size_t length);

/* Encode one page of the durable installed-table slot, with erased padding.
 * The caller commits only after validating the written image. */
bool weave_boot_encode_table_page(const WeaveBootTable*, size_t offset, uint8_t* page);
