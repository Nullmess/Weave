#include <furi_hal_dma.h>
#include <furi_hal_bus.h>

void furi_hal_dma_init_early(void) {
    furi_hal_bus_enable(FuriHalBusDMA1);
    furi_hal_bus_enable(FuriHalBusDMA2);
    furi_hal_bus_enable(FuriHalBusDMAMUX1);
}

void furi_hal_dma_deinit_early(void) {
    furi_hal_bus_disable(FuriHalBusDMA1);
    furi_hal_bus_disable(FuriHalBusDMA2);
    furi_hal_bus_disable(FuriHalBusDMAMUX1);
}

#ifdef WEAVE_EXPERIMENTAL_MPU_TASKS
#include "weave_dma_guard_i.h"
#include <core/check.h>

/* Capture the programmed count BEFORE EN. CNDTR subsequently decreases or
 * reloads in circular mode, so a live count alone is not a safe footprint. */
typedef struct {
    uint32_t config, peripheral, memory, count;
    bool recorded;
} DmaStart;
static DmaStart starts[2][7];
static uint32_t lease_base, lease_size;
static DMA_Channel_TypeDef* const channels[2][7] = {
    {DMA1_Channel1,DMA1_Channel2,DMA1_Channel3,DMA1_Channel4,DMA1_Channel5,DMA1_Channel6,DMA1_Channel7},
    {DMA2_Channel1,DMA2_Channel2,DMA2_Channel3,DMA2_Channel4,DMA2_Channel5,DMA2_Channel6,DMA2_Channel7},
};
#define DMA_GUARD_CONFIG (DMA_CCR_DIR | DMA_CCR_CIRC | DMA_CCR_PINC | DMA_CCR_MINC | DMA_CCR_PSIZE | DMA_CCR_MSIZE | DMA_CCR_MEM2MEM)
#define DMA_GUARD_CLOCKS (RCC_AHB1ENR_DMA1EN | RCC_AHB1ENR_DMA2EN | RCC_AHB1ENR_DMAMUX1EN)
#define DMA_GUARD_CPU2_CLOCKS (RCC_C2AHB1ENR_DMA1EN | RCC_C2AHB1ENR_DMA2EN | RCC_C2AHB1ENR_DMAMUX1EN)
static uint32_t lock(void) {
    uint32_t mask=__get_PRIMASK(); __disable_irq(); __DSB(); return mask;
}
static void unlock(uint32_t mask) { __DSB(); __set_PRIMASK(mask); }
static bool clocks_safe(void) {
    return (RCC->AHB1ENR & DMA_GUARD_CLOCKS)==DMA_GUARD_CLOCKS &&
           !(RCC->C2AHB1ENR & DMA_GUARD_CPU2_CLOCKS);
}
static bool range_valid(uint32_t base,uint32_t size) {
    return size && base>=SRAM1_BASE && (uint64_t)base+size<=(uint64_t)SRAM1_BASE+SRAM1_SIZE;
}
static bool disjoint(uint32_t address,uint32_t count,unsigned width_code,bool increment,
                     uint32_t base,uint32_t size) {
    if(!count || count>UINT16_MAX || width_code>2U) return false;
    const uint32_t width=1U<<width_code;
    const uint64_t end=(uint64_t)address+width*(uint64_t)(increment?count:1U);
    if((address & (width-1U)) || end>(UINT64_C(1)<<32)) return false;
    /* Reject the SRAM bit-band alias window conservatively, regardless of
     * which masters implement alias decoding on this silicon. */
    if(address<UINT32_C(0x08000000) ||
       (address<UINT32_C(0x24000000) && end>UINT32_C(0x22000000)) ||
       (address<UINT32_C(0x44000000) && end>UINT32_C(0x42000000)) ||
       /* Do not permit DMA to program DMA/DMAMUX, remap memory or change
        * clocks via another DMA transfer. Core system space is forbidden. */
       (address<UINT32_C(0x40020c00) && end>UINT32_C(0x40020000)) ||
       (address<UINT32_C(0x40010400) && end>UINT32_C(0x40010000)) ||
       (address<UINT32_C(0x58000400) && end>UINT32_C(0x58000000)) ||
       end>UINT32_C(0xe0000000)) return false;
    return end<=base || address>=(uint64_t)base+size;
}
static bool safe_start(DmaStart s,uint32_t base,uint32_t size) {
    return s.recorded &&
        disjoint(s.peripheral,s.count,(s.config & DMA_CCR_PSIZE)>>DMA_CCR_PSIZE_Pos,
                 !!(s.config & DMA_CCR_PINC),base,size) &&
        disjoint(s.memory,s.count,(s.config & DMA_CCR_MSIZE)>>DMA_CCR_MSIZE_Pos,
                 !!(s.config & DMA_CCR_MINC),base,size);
}
static bool all_safe(uint32_t base,uint32_t size) {
    if(!clocks_safe()) return false;
    for(unsigned d=0;d<2;++d) for(unsigned c=0;c<7;++c) {
        DMA_Channel_TypeDef* ch=channels[d][c];
        const uint32_t config=ch->CCR;
        if(!(config & DMA_CCR_EN)) continue;
        const DmaStart s=starts[d][c];
        if(!safe_start(s,base,size) || (config & DMA_GUARD_CONFIG)!=s.config ||
           ch->CPAR!=s.peripheral || ch->CMAR!=s.memory || ch->CNDTR>s.count) return false;
    }
    __DSB(); return clocks_safe();
}
bool weave_dma_guard_acquire(uint32_t base,uint32_t size) {
    if(__get_IPSR() || (__get_CONTROL() & CONTROL_nPRIV_Msk) || !range_valid(base,size)) return false;
    uint32_t mask=lock();
    bool ok=!lease_size && all_safe(base,size);
    if(ok) {lease_base=base;lease_size=size;}
    unlock(mask); return ok;
}
bool weave_dma_guard_valid(uint32_t base,uint32_t size) {
    uint32_t mask=lock();
    bool ok=size && lease_base==base && lease_size==size && all_safe(base,size);
    unlock(mask); return ok;
}
bool weave_dma_guard_release(uint32_t base,uint32_t size) {
    if(__get_IPSR() || (__get_CONTROL() & CONTROL_nPRIV_Msk)) return false;
    uint32_t mask=lock();
    bool ok=size && lease_base==base && lease_size==size && all_safe(base,size);
    if(ok) {lease_base=0;lease_size=0;}
    unlock(mask); return ok;
}
bool weave_dma_try_enable(DMA_TypeDef* dma,uint32_t channel) {
    if((!__get_IPSR() && (__get_CONTROL() & CONTROL_nPRIV_Msk)) ||
       (dma!=DMA1 && dma!=DMA2) || channel<1 || channel>7) return false;
    unsigned d=dma==DMA2,c=channel-1U;
    uint32_t mask=lock();
    DMA_Channel_TypeDef* ch=channels[d][c];
    const uint32_t config=ch->CCR;
    /* Never replace the original footprint of a still-running channel. */
    if(config & DMA_CCR_EN) {
        bool ok=!lease_size || all_safe(lease_base,lease_size);
        unlock(mask); return ok;
    }
    const DmaStart s={config & DMA_GUARD_CONFIG,ch->CPAR,ch->CMAR,ch->CNDTR,true};
    bool ok=!lease_size || (all_safe(lease_base,lease_size) && safe_start(s,lease_base,lease_size));
    if(ok) {
        starts[d][c]=s;
        LL_DMA_EnableChannel(dma,channel);
        __DSB();
    }
    unlock(mask); return ok;
}
void weave_dma_enable_checked(DMA_TypeDef* dma,uint32_t channel) {
    /* Legacy callers have void APIs and cannot safely continue after refusal.
     * Fail closed instead of silently leaving an IRQ/semaphore wait hung. */
    if(!weave_dma_try_enable(dma,channel)) furi_crash("DMA isolation");
}
#endif
