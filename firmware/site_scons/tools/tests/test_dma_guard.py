#!/usr/bin/env python3
"""Exercise the real DMA lease and start gate, using STM32 register doubles."""
from pathlib import Path
import re
import subprocess
import tempfile

HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2]
HAL=ROOT/'targets/f7/furi_hal'
INC=ROOT/'targets/furi_hal_include'
# All non-vendor compiled LL starts must go through the guard. HAL_DMA_Start
# is not linked (stm32wb.scons compiles LL files, not vendor HAL sources).
for directory in (ROOT/'applications', ROOT/'targets', ROOT/'lib'):
    for p in directory.rglob('*.c'):
        rel=p.relative_to(ROOT)
        if len(rel.parts)>1 and rel.parts[1] in ('stm32wb_hal','stm32wb_cmsis','cmsis_core','FreeRTOS-Kernel'):
            continue
        if p==HAL/'furi_hal_dma.c': continue
        text=p.read_text(errors='replace')
        assert not re.search(r'\b(?:LL_DMA_EnableChannel|HAL_DMA_Start(?:_IT)?|__HAL_DMA_ENABLE)\s*\(',text),rel
        assert not re.search(r'(?:CCR\s*[^;\n]*DMA_CCR_EN|DMA_CCR_EN[^;\n]*CCR)',text),rel
with tempfile.TemporaryDirectory() as d:
    p=Path(d); (p/'core').mkdir()
    (p/'core/check.h').write_text('#include <assert.h>\n#define furi_crash(...) assert(0)\n')
    (p/'furi_hal_bus.h').write_text('enum { FuriHalBusDMA1,FuriHalBusDMA2,FuriHalBusDMAMUX1 };\nvoid furi_hal_bus_enable(int);\nvoid furi_hal_bus_disable(int);\n')
    (p/'stm32wbxx_ll_dma.h').write_text(r'''
#pragma once
#include <stdint.h>
typedef struct { volatile uint32_t CCR,CNDTR,CPAR,CMAR; } DMA_Channel_TypeDef;
typedef struct { unsigned d; } DMA_TypeDef;
extern DMA_TypeDef mock_dma[2];
extern DMA_Channel_TypeDef regs[2][7];
typedef struct { volatile uint32_t AHB1ENR,C2AHB1ENR; } MockRcc;
extern MockRcc rcc;
#define RCC (&rcc)
#define DMA1  (&mock_dma[0])
#define DMA2  (&mock_dma[1])
#define DMA_CCR_EN 1U
#define DMA_CCR_DIR (1U<<4)
#define DMA_CCR_CIRC (1U<<5)
#define DMA_CCR_PINC (1U<<6)
#define DMA_CCR_MINC (1U<<7)
#define DMA_CCR_PSIZE_Pos 8U
#define DMA_CCR_MSIZE_Pos 10U
#define DMA_CCR_PSIZE (3U<<8)
#define DMA_CCR_MSIZE (3U<<10)
#define DMA_CCR_MEM2MEM (1U<<14)
#define RCC_AHB1ENR_DMA1EN 1U
#define RCC_AHB1ENR_DMA2EN 2U
#define RCC_AHB1ENR_DMAMUX1EN 4U
#define RCC_C2AHB1ENR_DMA1EN 1U
#define RCC_C2AHB1ENR_DMA2EN 2U
#define RCC_C2AHB1ENR_DMAMUX1EN 4U
#define CONTROL_nPRIV_Msk 1U
#define SRAM1_BASE 0x20000000U
#define SRAM1_SIZE 0x30000U
uint32_t __get_PRIMASK(void);
uint32_t __get_IPSR(void);
uint32_t __get_CONTROL(void);
void __disable_irq(void);
void __set_PRIMASK(uint32_t);
void __DSB(void);
void LL_DMA_EnableChannel(DMA_TypeDef*,uint32_t);
''' + '\n'.join(f'#define DMA{d+1}_Channel{c+1} (&regs[{d}][{c}])' for d in range(2) for c in range(7)))
    exe=p/'test'
    subprocess.run(['gcc','-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie','-DWEAVE_EXPERIMENTAL_MPU_TASKS','-I',str(p),'-I',str(HAL),'-I',str(INC),str(HAL/'furi_hal_dma.c'),str(HERE/'test_dma_guard.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
