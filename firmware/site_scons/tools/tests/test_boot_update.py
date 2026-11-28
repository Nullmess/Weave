#!/usr/bin/env python3
"""Offline signing, real OTP journal/DFU policy, simulated RTOS/flash; no device writes."""
import importlib.util
from pathlib import Path
import struct
import sys
import subprocess
import tempfile
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
TOOLS = HERE.parent
LIB = ROOT / 'lib/update_util'
SRC = ROOT / 'applications/services/weave'
MONO = ROOT / 'lib/monocypher-4.0.3/src'
spec = importlib.util.spec_from_file_location('sign_boot_update', TOOLS/'sign_boot_update.py')
sign = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sign)


FIRST_STAGE = "--first-stage" in sys.argv[1:]
BASE = sign.RELOCATED_BASE if FIRST_STAGE else sign.BASE


def dfu(image):
    element = struct.pack('<II', BASE, len(image)) + image
    target = struct.pack('<6sBI255sII', b'Target', 0, 1, b'CPU1', len(element), 1) + element
    data = struct.pack('<5sBIB', b'DfuSe', 1, len(target)+11, 1) + target
    data += struct.pack('<HHHH3sB', 0xffff, 0xdf11, 0x0483, 0x011a, b'UFD', 16)
    return data + struct.pack('<I', ~zlib.crc32(data) & 0xffffffff)


def init(data):
    return '{'+','.join(str(b) for b in data)+'}'


with tempfile.TemporaryDirectory() as tmp:
    p = Path(tmp)
    package = p/'one'; package.mkdir()
    other = p/'two'; other.mkdir()
    key = p/'key.pem'
    subprocess.run(['openssl','genpkey','-algorithm','ED25519','-out',str(key)],check=True)
    scope = bytes(range(32))
    stage = struct.pack('<II',0x20030000,0x20000009)+b'\x00\xbf'*20
    image = bytes((i*17+3)%256 for i in range(8192+17))
    if FIRST_STAGE:
        def with_vectors(payload, base):
            vectors = struct.pack('<II', 0x20030000, base + 79 * 4 + 1) + bytes(77 * 4)
            return vectors + payload[len(vectors):]
        stage = with_vectors(bytes(1024), 0x20000000)
        image = with_vectors(image, BASE)
        assert sign.vectors_valid(image, BASE) and sign.vectors_valid(stage, 0x20000000)
        assert not sign.vectors_valid(image, sign.BASE)
    def make(directory, version, generation, image):
        (directory/'updater.bin').write_bytes(stage)
        (directory/'firmware.dfu').write_bytes(dfu(image))
        return sign.prepare(directory/'updater.bin',directory/'firmware.dfu',version,scope,generation,key,p/f'anchor{generation}',FIRST_STAGE)
    pk=make(package,'1.0.4',1,image)
    make(other,'1.0.5',2,image[:-1]+b'\xff')
    assert sign.firmware_image(dfu(image),BASE) == image
    for invalid in (dfu(image)[:-1],dfu(image)+b'x',b'bad',dfu(image)[:285]+b'\0'*4+dfu(image)[289:]):
        try: sign.firmware_image(invalid,BASE)
        except ValueError: pass
        else: raise AssertionError('invalid DFU accepted')
    try: make(package,'1.0.4',1,image)
    except ValueError: pass
    else: raise AssertionError('existing output overwritten')
    if FIRST_STAGE:
        table = (package/'weave.boot').read_bytes()
        assert table[:8] == b'WVBOOT2\0'
        assert (package/'weave-installed-table.bin').read_bytes() == struct.pack('<I', len(table)) + table
        sys.path.insert(0, str(TOOLS))
        from recover_secure_boot import checked_package, prepare_sd, transmit
        table_bytes, stage_bytes, files = checked_package(package)
        assert table_bytes == table and stage_bytes == stage
        sd = p/'sd'; sd.mkdir(); prepare_sd(sd, files)
        assert (sd/'.fupdate').read_bytes() == b'/ext/weave-recovery/update.fuf'
        assert (sd/'weave-recovery'/'weave.boot').read_bytes() == table
        import types
        class MockSerial:
            def __init__(self, port, baud, **kwargs):
                assert port == 'mock' and baud == 115200
                self.writes = []
            def __enter__(self): return self
            def __exit__(self, *args):
                assert self.writes == [b'WVRCV2\0\0'+struct.pack('<II',len(table),len(stage)),table,stage]
            def read(self, n): return b'R' if not self.writes else b'\x06'
            def write(self, data): self.writes.append(data); return len(data)
            def flush(self): pass
        previous_serial = sys.modules.get('serial')
        sys.modules['serial'] = types.SimpleNamespace(Serial=MockSerial)
        try: transmit('mock', table, stage)
        finally:
            if previous_serial is None: del sys.modules['serial']
            else: sys.modules['serial'] = previous_serial
        try: prepare_sd(sd, files)
        except ValueError: pass
        else: raise AssertionError('Existing SD data overwritten')
        bad = package/'updater.bin'; bad.write_bytes(stage[:-1]+bytes([stage[-1]^1]))
        try: checked_package(package)
        except ValueError: pass
        else: raise AssertionError('Tampered recovery stage accepted')
        bad.write_bytes(stage)
        try: sign.firmware_image(dfu(image))
        except ValueError: pass
        else: raise AssertionError('relocated image accepted by legacy signer')
    (p/'storage').mkdir(); (p/'toolbox').mkdir(); (p/'mbedtls').mkdir()
    (p/'storage/storage.h').write_text('''#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {uint8_t* data; size_t size,pos;} File;
bool storage_file_is_open(File*); uint64_t storage_file_size(File*); uint64_t storage_file_tell(File*);
bool storage_file_seek(File*,uint32_t,bool); size_t storage_file_read(File*,void*,size_t);
''')
    (p/'toolbox/crc32_calc.h').write_text('''#pragma once
#include "dfu_file.h"
uint32_t crc32_calc_file(File*,DfuPageTaskProgressCb,void*);
''')
    (p/'mbedtls/sha256.h').write_text('''#pragma once
#include <openssl/sha.h>
static inline int mbedtls_sha256(const unsigned char* p,size_t n,unsigned char* d,int is224){return is224 || !SHA256(p,n,d) ? -1 : 0;}
''')
    (p/'furi_hal.h').write_text('''#pragma once
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define furi_assert assert
size_t furi_hal_flash_get_page_size(void); size_t furi_hal_flash_get_base(void);
int16_t furi_hal_flash_get_page_number(size_t);
''')
    (p/'stm32wbxx.h').write_text('''#pragma once
#include <stdint.h>
extern uint8_t otp[288];
#define OTP_AREA_BASE ((uintptr_t)otp-128U)
#define CONTROL_nPRIV_Msk 1U
#define CONTROL_SPSEL_Msk 2U
uint32_t __get_IPSR(void);uint32_t __get_CONTROL(void);uint32_t __get_PRIMASK(void);uint32_t __get_BASEPRI(void);
''')
    (p/'furi.h').write_text('#pragma once\n#include <stdbool.h>\n#include <stdlib.h>\n#include <string.h>\n')
    (p/'stm32wb55_linker.h').write_text('extern char _stack_size;\n')
    (p/'FreeRTOS.h').write_text('''#pragma once
#include <stdint.h>
typedef uint32_t StackType_t; typedef int BaseType_t; typedef uint32_t TickType_t;
typedef struct {int dummy;} StaticTask_t; typedef void* TaskHandle_t;
#define taskSCHEDULER_NOT_STARTED 0
#define taskSCHEDULER_RUNNING 1
#define pdMS_TO_TICKS(x) (x)
void vPortFree(void*);
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)
''')
    (p/'task.h').write_text('''#pragma once
#include "FreeRTOS.h"
BaseType_t xTaskGetSchedulerState(void); unsigned uxTaskPriorityGet(TaskHandle_t);
TaskHandle_t xTaskCreateStatic(void(*)(void*),const char*,unsigned,void*,unsigned,StackType_t*,StaticTask_t*);
void vTaskSuspend(TaskHandle_t);void vTaskDelete(TaskHandle_t);void vTaskDelay(TickType_t);TickType_t xTaskGetTickCount(void);
''')
    (p/'fixture.h').write_text('\n'.join('static const uint8_t '+name+'[]='+init(data)+';' for name,data in {
        'anchor1':(p/'anchor1').read_bytes(),'anchor2':(p/'anchor2').read_bytes(),
        'table1':(package/'weave.boot').read_bytes(),'table2':(other/'weave.boot').read_bytes(),
        'manifest':(package/'update.fuf').read_bytes(),'stage':stage,'dfu_data':dfu(image),'installed':image,
    }.items()))
    exe=p/'boot'
    flags=['-DWEAVE_BOOT_OTP_AUTHENTICATION=1','-DWEAVE_BOOT_OTP_OFFSET=128','-DWEAVE_BOOT_OTP_SIZE=288',
           '-DWEAVE_BOOT_OTP_ROOT_KEY='+init(pk),'-DWEAVE_BOOT_OTP_SCOPE='+init(scope)]
    if FIRST_STAGE: flags.append('-DWEAVE_BOOT_FIRST_STAGE=1')
    subprocess.run(['gcc','-std=c11','-O1','-g','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie',*flags,
        '-I',str(p),'-I',str(LIB),'-I',str(SRC),'-I',str(MONO),'-I',str(MONO/'optional'),
        str(LIB/'weave_boot_policy.c'),str(LIB/'weave_boot_first_stage.c'),str(LIB/'weave_boot_otp.c'),str(LIB/'dfu_file.c'),
        str(SRC/'weave_otp_anchor.c'),str(MONO/'monocypher.c'),str(MONO/'optional/monocypher-ed25519.c'),
        str(HERE/'test_boot_update.c'),'-lcrypto','-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
