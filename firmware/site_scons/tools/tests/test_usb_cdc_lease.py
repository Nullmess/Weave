#!/usr/bin/env python3
"""Compile the real CDC interface with libusb endpoint doubles and sanitizers."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
HAL = ROOT/'targets/f7/furi_hal'
INC = ROOT/'targets/furi_hal_include'
USB = ROOT/'lib/libusb_stm32/inc'

with tempfile.TemporaryDirectory(prefix='weave-cdc-') as tmp:
    p = Path(tmp)
    (p/'furi.h').write_text('''#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define UNUSED(x) ((void)(x))
#define FURI_PACKED __attribute__((packed))
#define furi_check(x) assert(x)
#define FURI_CRITICAL_ENTER() do {} while(0)
#define FURI_CRITICAL_EXIT() do {} while(0)
''')
    (p/'furi_hal_version.h').write_text('''#pragma once
const char* furi_hal_version_get_name_ptr(void);
const char* furi_hal_version_get_device_name_ptr(void);
''')
    exe = p/'test'
    subprocess.run(['gcc','-DSTM32WB55xx','-include','stdint.h','-include','stdbool.h','-std=gnu11','-O1','-g','-Wall','-Wextra','-Werror',
                    '-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie',
                    '-I',str(p),'-I',str(HAL),'-I',str(INC),'-I',str(USB),
                    str(HAL/'furi_hal_usb_cdc.c'),str(HERE/'test_usb_cdc_lease.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
