#pragma once

/** Presets radio */
typedef enum {
    FuriHalSubGhzPresetIDLE, /**< Cfg par défaut */
    FuriHalSubGhzPresetOok270Async, /**< OOK, bandwidth 270kHz, async */
    FuriHalSubGhzPresetOok650Async, /**< OOK, bandwidth 650kHz, async */
    FuriHalSubGhzPreset2FSKDev238Async, /**< FM, deviation 2.380371 kHz, async */
    FuriHalSubGhzPreset2FSKDev12KAsync, /**< FM, deviation ~12 kHz, async */
    FuriHalSubGhzPreset2FSKDev476Async, /**< FM, deviation 47.60742 kHz, async */
    FuriHalSubGhzPresetMSK99_97KbAsync, /**< MSK, deviation 47.60742 kHz, 99.97Kb/s, async */
    FuriHalSubGhzPresetGFSK9_99KbAsync, /**< GFSK, deviation 19.042969 kHz, 9.996Kb/s, async */
    FuriHalSubGhzPresetCustom, /** Preset custom */
} FuriHalSubGhzPreset;
