#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* QH-433 / Treadmill37 OOK statique, 37 bits, 300/900 us, gap 6 ms */
typedef struct {
    uint64_t data;
    uint8_t bits;
    uint8_t state;
    uint32_t last_high;
} SubGhzTreadmill37Codec;

typedef struct {
    bool level;
    uint32_t duration;
} SubGhzTreadmill37Pulse;

void subghz_treadmill37_codec_reset(SubGhzTreadmill37Codec* codec);
/* Vrai seulement si frame complète et valide */
bool subghz_treadmill37_codec_feed(
    SubGhzTreadmill37Codec* codec,
    bool level,
    uint32_t duration,
    uint64_t* result);
/* Écrit 74 pulses ; 0 si key/size/capacity invalide */
size_t subghz_treadmill37_codec_encode(
    uint64_t key,
    uint8_t bits,
    SubGhzTreadmill37Pulse* output,
    size_t capacity);
