#!/usr/bin/env python3
"""Native port routing with synthetic exception registers and stack memory."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
GLUE = HERE.parents[2] / 'lib/FreeRTOS-glue'
with tempfile.TemporaryDirectory(prefix='weave-svc-router-') as d:
    p = Path(d)
    (p/'core').mkdir()
    (p/'core/check.h').write_text('''#pragma once
_Noreturn void mock_crash(const char*);
#define furi_crash(x) mock_crash(x)
''')
    (p/'stm32wbxx.h').write_text('''#pragma once
#include <stdint.h>
#define CONTROL_nPRIV_Msk 1U
#define FLASH_BASE 0x08000000U
#define SRAM1_BASE 0x20000000U
uint32_t __get_IPSR(void);
uint32_t __get_CONTROL(void);
uint32_t __get_PRIMASK(void);
''')
    (p/'stm32wb55_linker.h').write_text('''extern const char _stack_end, _stack_size;
''')
    exe = p/'test'
    subprocess.run(['gcc','-std=c11','-O1','-g','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie',
        '-I',str(p),'-I',str(GLUE),str(GLUE/'weave_svc_router.c'),str(HERE/'test_svc_router.c'),
        '-Wl,--defsym,_stack_end=0x20030000','-Wl,--defsym,_stack_size=0x400',
        '-Wl,--defsym,_etext=0x08002000','-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
