#pragma once

/* The relocated profile reserves the reset verifier and an authenticated
 * update-table slot. All addresses are CPU1 Flash, not CPU2 radio storage. */
#define WEAVE_BOOT_FLASH_BASE       0x08000000U
#define WEAVE_BOOT_FIRST_STAGE_SIZE 0x8000U
#define WEAVE_BOOT_TABLE_BASE       0x08008000U
#define WEAVE_BOOT_TABLE_SLOT_SIZE  0x3000U
#define WEAVE_BOOT_APP_BASE         0x0800B000U
#define WEAVE_BOOT_FLASH_END        0x08100000U
#define WEAVE_BOOT_RAM_BASE         0x20000000U
#define WEAVE_BOOT_RAM_TOP          0x20030000U
#define WEAVE_BOOT_RECOVERY_MAX     0x2B000U
#define WEAVE_BOOT_VECTOR_WORDS     79U

#ifdef WEAVE_BOOT_FIRST_STAGE
#if WEAVE_BOOT_FIRST_STAGE != 1 || !defined(WEAVE_BOOT_OTP_AUTHENTICATION) || WEAVE_BOOT_OTP_AUTHENTICATION != 1 || defined(WEAVE_OTP_PROVISIONING_ENABLED)
#error "First-stage profile requires explicit read-only OTP-authenticated updates"
#endif
#endif
