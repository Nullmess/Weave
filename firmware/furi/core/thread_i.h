#pragma once

#include "thread.h"

void furi_thread_init(void);

void furi_thread_scrub(void);

size_t furi_thread_get_configured_stack_size(const FuriThread* thread);
