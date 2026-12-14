#pragma once

#include "st25r3916_reg.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ST25R3916_IRQ_MASK_ALL  (uint32_t)(0xFFFFFFFFUL) /** Toutes les sources d'IRQ ST25R3916 */
#define ST25R3916_IRQ_MASK_NONE (uint32_t)(0x00000000UL) /* Aucune source IRQ ST25R3916 */

/** Registre interruption principal */
#define ST25R3916_IRQ_MASK_OSC (uint32_t)(0x00000080U) /** IRQ oscillateur stable ST25R3916 */
#define ST25R3916_IRQ_MASK_FWL (uint32_t)(0x00000040U) /** IRQ niveau FIFO ST25R3916 */
#define ST25R3916_IRQ_MASK_RXS (uint32_t)(0x00000020U) /* IRQ ST25R3916, début réception */
#define ST25R3916_IRQ_MASK_RXE (uint32_t)(0x00000010U) /* IRQ ST25R3916, fin réception */
#define ST25R3916_IRQ_MASK_TXE \
    (uint32_t)(0x00000008U) /* IRQ ST25R3916, fin transmission */
#define ST25R3916_IRQ_MASK_COL (uint32_t)(0x00000004U) /** IRQ bit collision ST25R3916 */
#define ST25R3916_IRQ_MASK_RX_REST \
    (uint32_t)(0x00000002U) /** IRQ restart auto réception ST25R3916 */
#define ST25R3916_IRQ_MASK_RFU (uint32_t)(0x00000001U) /** IRQ RFU ST25R3916 */

#define ST25R3916_IRQ_MASK_DCT \
    (uint32_t)(0x00008000U) /* IRQ ST25R3916, fin commande directe */
#define ST25R3916_IRQ_MASK_NRE \
    (uint32_t)(0x00004000U) /** IRQ timer no-response expiré ST25R3916 */
#define ST25R3916_IRQ_MASK_GPE \
    (uint32_t)(0x00002000U) /** IRQ timer general purpose expiré ST25R3916 */
#define ST25R3916_IRQ_MASK_EON (uint32_t)(0x00001000U) /* IRQ ST25R3916, champ externe actif */
#define ST25R3916_IRQ_MASK_EOF \
    (uint32_t)(0x00000800U) /** IRQ champ externe off ST25R3916 */
#define ST25R3916_IRQ_MASK_CAC \
    (uint32_t)(0x00000400U) /** IRQ collision pendant RF collision avoidance ST25R3916 */
#define ST25R3916_IRQ_MASK_CAT \
    (uint32_t)(0x00000200U) /** IRQ minimum guard time expiré ST25R3916 */
#define ST25R3916_IRQ_MASK_NFCT \
    (uint32_t)(0x00000100U) /** IRQ bit rate initiator reconnu ST25R3916 */

#define ST25R3916_IRQ_MASK_CRC (uint32_t)(0x00800000U) /** IRQ erreur CRC ST25R3916 */
#define ST25R3916_IRQ_MASK_PAR (uint32_t)(0x00400000U) /** IRQ erreur parité ST25R3916 */
#define ST25R3916_IRQ_MASK_ERR2 \
    (uint32_t)(0x00200000U) /** IRQ soft framing error ST25R3916 */
#define ST25R3916_IRQ_MASK_ERR1 \
    (uint32_t)(0x00100000U) /** IRQ hard framing error ST25R3916 */
#define ST25R3916_IRQ_MASK_WT (uint32_t)(0x00080000U) /** IRQ wake-up ST25R3916 */
#define ST25R3916_IRQ_MASK_WAM \
    (uint32_t)(0x00040000U) /* IRQ ST25R3916, wakeup amplitude */
#define ST25R3916_IRQ_MASK_WPH \
    (uint32_t)(0x00020000U) /* IRQ ST25R3916, wakeup phase */
#define ST25R3916_IRQ_MASK_WCAP \
    (uint32_t)(0x00010000U) /* Wakeup ST25R3916, mesure capacitance */

/** Registre interruption passive target */
#define ST25R3916_IRQ_MASK_PPON2 \
    (uint32_t)(0x80000000U) /* IRQ ST25R3916, timer attente champ PPON2 */
#define ST25R3916_IRQ_MASK_SL_WL \
    (uint32_t)(0x40000000U) /** IRQ niveau slot passive target ST25R3916 */
#define ST25R3916_IRQ_MASK_APON \
    (uint32_t)(0x20000000U) /* IRQ anticollision terminée et field on */
#define ST25R3916_IRQ_MASK_RXE_PTA \
    (uint32_t)(0x10000000U) /* RXE ST25R3916 avec IRQ réponse automatique */
#define ST25R3916_IRQ_MASK_WU_F \
    (uint32_t)(0x08000000U) /** IRQ passive target 212/424b/s active ST25R3916 */
#define ST25R3916_IRQ_MASK_RFU2 (uint32_t)(0x04000000U) /** IRQ RFU2 ST25R3916 */
#define ST25R3916_IRQ_MASK_WU_A_X \
    (uint32_t)(0x02000000U) /** IRQ état passive target 106kb/s active* ST25R3916 */
#define ST25R3916_IRQ_MASK_WU_A \
    (uint32_t)(0x01000000U) /** IRQ état passive target 106kb/s active ST25R3916 */

void st25r3916_mask_irq(const FuriHalSpiBusHandle* handle, uint32_t mask);

uint32_t st25r3916_get_irq(const FuriHalSpiBusHandle* handle);

/* Écriture FIFO, longueur en bits */

void st25r3916_write_fifo(const FuriHalSpiBusHandle* handle, const uint8_t* buff, size_t bits);

/* Capacité buffer en octets, buff_bits reçoit bits lus */

bool st25r3916_read_fifo(
    const FuriHalSpiBusHandle* handle,
    uint8_t* buff,
    size_t buff_size,
    size_t* buff_bits);

#ifdef __cplusplus
}
#endif
