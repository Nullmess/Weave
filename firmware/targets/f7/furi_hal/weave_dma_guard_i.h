#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stm32wbxx_ll_dma.h>

#ifdef WEAVE_EXPERIMENTAL_MPU_TASKS
/* Internal CPU1 DMA policy. A lease spans the entire restricted execution,
 * including privileged broker work and task teardown. No CPU2 trust claim. */
bool weave_dma_guard_acquire(uint32_t base, uint32_t size);
bool weave_dma_guard_valid(uint32_t base, uint32_t size);
bool weave_dma_guard_release(uint32_t base, uint32_t size);
bool weave_dma_try_enable(DMA_TypeDef* dma, uint32_t channel);
void weave_dma_enable_checked(DMA_TypeDef* dma, uint32_t channel);
#else
#define weave_dma_guard_valid(base,size) (false)
#define weave_dma_enable_checked(...) LL_DMA_EnableChannel(__VA_ARGS__)
#endif
