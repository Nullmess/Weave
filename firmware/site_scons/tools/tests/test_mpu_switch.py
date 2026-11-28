#!/usr/bin/env python3
"""Host tests of the opt-in PendSV policy with synthetic CPU/task state."""
from pathlib import Path
import subprocess
import tempfile

HERE=Path(__file__).resolve().parent
GLUE=HERE.parents[2]/'lib/FreeRTOS-glue'
with tempfile.TemporaryDirectory(prefix='weave-mpu-switch-') as d:
    p=Path(d)
    (p/'core').mkdir()
    (p/'core/check.h').write_text('''#pragma once
_Noreturn void mock_crash(const char*);
#define furi_crash(x) mock_crash(x)
''')
    (p/'FreeRTOS.h').write_text('#pragma once\n')
    (p/'task.h').write_text('''#pragma once
#define taskSCHEDULER_SUSPENDED 1
int xTaskGetSchedulerState(void);
void* xTaskGetCurrentTaskHandle(void);
''')
    (p/'stm32wbxx.h').write_text('''#pragma once
#include <stdint.h>
#define CONTROL_nPRIV_Msk 1U
#define CONTROL_FPCA_Msk 4U
typedef struct {uint32_t CPACR,CFSR,ICSR;} MockScb;
#define SCB_ICSR_PENDSVSET_Msk (1U<<28)
extern MockScb mock_scb;
#define SCB (&mock_scb)
uint32_t __get_IPSR(void);
uint32_t __get_PRIMASK(void);
uint32_t __get_CONTROL(void);
void __DSB(void);
void __ISB(void);
''')
    exe=p/'test'
    subprocess.run(['gcc','-std=c11','-O1','-g','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie',
        '-DWEAVE_EXPERIMENTAL_MPU_TASKS','-I',str(p),'-I',str(GLUE),
        str(GLUE/'weave_mpu_switch.c'),str(HERE/'test_mpu_switch.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
