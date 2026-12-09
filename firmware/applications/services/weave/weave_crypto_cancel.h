#pragma once
#include <stdbool.h>
/* Internal coordinator checkpoints, not exported to FAPs. Task context only. */
#ifdef WEAVE_RESTRICTED_FAP
bool weave_deferred_crypto_checkpoint(void);
bool weave_deferred_crypto_commit(void);
#else
static inline bool weave_deferred_crypto_checkpoint(void) { return true; }
static inline bool weave_deferred_crypto_commit(void) { return true; }
#endif
