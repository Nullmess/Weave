#!/usr/bin/env python3
"""Host tests of the internal MPU layout planner and SVC frame gateway."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
SRC = HERE.parents[2] / 'applications/services/weave'
with tempfile.TemporaryDirectory(prefix='weave-mpu-context-') as tmp:
    exe = Path(tmp) / 'test'
    subprocess.run(['gcc', '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie',
                    '-I', str(SRC), str(SRC/'weave_hardware_policy.c'),
                    str(SRC/'weave_mpu_context.c'), str(SRC/'weave_deferred.c'), str(SRC/'weave_security_kdf.c'), str(HERE/'test_mpu_context.c'),
                    '-lcrypto', '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    exe = Path(tmp) / 'arena'
    subprocess.run(['gcc', '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie',
                    '-I', str(SRC), str(SRC/'weave_hardware_policy.c'),
                    str(SRC/'weave_mpu_context.c'), str(SRC/'weave_mpu_arena.c'),
                    str(HERE/'test_mpu_arena.c'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    # Exercise the exact native adapter with register doubles. This does not
    # prove bus-master exclusion or actual exception behavior on the STM32WB.
    mock = Path(tmp)
    (mock/'mbedtls').mkdir()
    (mock/'mbedtls/sha256.h').write_text('''#include <stddef.h>
#include <stdint.h>
int mbedtls_sha256(const uint8_t*,size_t,uint8_t*,int);
''')
    (mock/'stm32wbxx.h').write_text('''#pragma once
#include <stdint.h>
typedef struct { uint32_t CCR; } DMA_Channel_TypeDef;
typedef struct { uint32_t AHB1ENR; } MockRcc;
typedef struct { uint32_t FPCCR; } MockFpu;
extern MockRcc rcc;
extern MockFpu fpu;
extern DMA_Channel_TypeDef mock_channels[2][7];
#define RCC (&rcc)
#define FPU (&fpu)
#define RCC_AHB1ENR_DMA1EN 1U
#define RCC_AHB1ENR_DMA2EN 2U
#define DMA_CCR_EN 1U
#define FPU_FPCCR_LSPACT_Msk 1U
#define CONTROL_nPRIV_Msk 1U
#define SRAM1_BASE 0x20000000U
#define SRAM1_SIZE 0x30000U
uint32_t __get_IPSR(void);
uint32_t __get_PRIMASK(void);
uint32_t __get_PSP(void);
uint32_t __get_CONTROL(void);
void __DSB(void);
''' + '\n'.join(f'#define DMA{d+1}_Channel{c+1} (&mock_channels[{d}][{c}])'
                  for d in range(2) for c in range(7)) + '\n')
    (mock/'weave_dma_guard_i.h').write_text('#pragma once\n#include <stdbool.h>\n#include <stdint.h>\nbool weave_dma_guard_valid(uint32_t,uint32_t);\n')
    exe = mock/'native'
    subprocess.run(['gcc', '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie',
                    '-I', str(mock), '-I', str(SRC), '-I', str(HERE.parents[2]/'lib/FreeRTOS-glue'),
                    str(SRC/'weave_mpu_context_stm32.c'),
                    str(HERE/'test_mpu_native.c'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
