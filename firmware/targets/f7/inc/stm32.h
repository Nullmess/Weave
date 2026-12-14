#ifndef _STM32_H_
#define _STM32_H_

/* Modifie un bitfield */
#define _BMD(reg, msk, val) (reg) = (((reg) & ~(msk)) | (val))
/* Met à 1 un bitfield */
#define _BST(reg, bits)     (reg) = ((reg) | (bits))
/* Met à 0 un bitfield */
#define _BCL(reg, bits)     (reg) = ((reg) & ~(bits))
/* Attend que le bitfield soit à 1 */
#define _WBS(reg, bits)     while(((reg) & (bits)) == 0)
/* Attend que le bitfield soit à 0 */
#define _WBC(reg, bits)     while(((reg) & (bits)) != 0)

#define _WVL(reg, msk, val) while(((reg) & (msk)) != (val))
/* Valeur du bit */
#define _BV(bit)            (0x01 << (bit))

#include "stm32wbxx.h"

#endif
