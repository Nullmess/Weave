#!/usr/bin/env python3
"""Host policy and exact HAL MPU source tests. Neither proves hardware isolation."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SRC = ROOT / 'applications/services/weave'
HAL = ROOT / 'targets/f7/furi_hal/furi_hal_mpu.c'
FLAGS = ['gcc', '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
         '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie']

MOCK = r'''
#pragma once
#include <stdint.h>
#define LL_MPU_ACCESS_BUFFERABLE 1U
#define LL_MPU_ACCESS_CACHEABLE 2U
#define LL_MPU_ACCESS_SHAREABLE 4U
#define LL_MPU_TEX_LEVEL1 8U
#define LL_MPU_INSTRUCTION_ACCESS_ENABLE 0U
#define LL_MPU_CTRL_PRIVILEGED_DEFAULT 4U
#define LL_MPU_REGION_NO_ACCESS 0U
#define LL_MPU_REGION_PRIV_RO_URO 0x06000000U
#define LL_MPU_REGION_PRIV_RO 0x05000000U
#define MPU_RASR_SIZE_Pos 8U
#define MPU_RASR_XN_Msk (1UL << 28)
uint32_t __get_PRIMASK(void);
void __disable_irq(void);
void __set_PRIMASK(uint32_t);
void __DSB(void);
void __ISB(void);
void LL_MPU_Enable(uint32_t);
void LL_MPU_Disable(void);
void LL_MPU_ConfigRegion(uint32_t, uint32_t, uint32_t, uint32_t);
void LL_MPU_DisableRegion(uint32_t);
'''
TEST = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "furi_hal_mpu.h"
#include "stm32wbxx_ll_cortex.h"
char _stack_end, _stack_size;
static uint32_t mask, enabled=1, barriers, writes, region, address, attrs, disabled;
uint32_t __get_PRIMASK(void){return mask;}
void __disable_irq(void){mask=1;}
void __set_PRIMASK(uint32_t x){mask=x;}
void __DSB(void){++barriers;}
void __ISB(void){++barriers;}
void LL_MPU_Enable(uint32_t x){(void)x;enabled=1;}
void LL_MPU_Disable(void){assert(!"Unexpected global disable");}
void LL_MPU_DisableRegion(uint32_t r){assert(enabled && mask);disabled=r;++writes;}
void LL_MPU_ConfigRegion(uint32_t r,uint32_t s,uint32_t a,uint32_t at){
  assert(enabled && mask && disabled==r && s==0);region=r;address=a;attrs=at;++writes;
}
extern void furi_hal_mpu_set_stack_protection(uint32_t*);
int main(void){
  for(unsigned saved=0;saved<2;++saved){
    mask=saved;
    for(unsigned offset=0;offset<64;offset+=4){
      uint32_t addr=0x20001000+offset;
      furi_hal_mpu_set_stack_protection((uint32_t*)(uintptr_t)addr);
      assert(mask==saved && enabled && region==2 && address==((addr+31U)&~31U));
      assert((attrs&0x07000000U)==0x05000000U);
      assert(attrs & MPU_RASR_XN_Msk);
    }
    furi_hal_mpu_protect_no_access(FuriHalMpuRegion3,0x20002000,FuriHalMPURegionSize32B);
    assert(mask==saved && region==3 && address==0x20002000);
    assert(attrs & MPU_RASR_XN_Msk);
    furi_hal_mpu_protect_read_only(FuriHalMpuRegion3,0x20002000,FuriHalMPURegionSize32B);
    assert(!(attrs & MPU_RASR_XN_Msk));
    furi_hal_mpu_protect_disable(FuriHalMpuRegion3);assert(mask==saved && disabled==3);
  }
  assert(writes==74 && barriers>100);
  puts("HAL MPU: 32-byte alignment, region-local update, barriers and PRIMASK preservation PASS");
}
'''

if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='weave-hw-policy-') as tmp:
        p = Path(tmp)
        exe = p/'policy'
        subprocess.run([*FLAGS, '-I',str(SRC),str(SRC/'weave_hardware_policy.c'),
                        str(HERE/'test_hardware_policy.c'),'-lcrypto','-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
        exe = p/'trusted-record'
        subprocess.run([*FLAGS, '-I',str(SRC),str(SRC/'weave_hardware_policy.c'),
                        str(SRC/'weave_trusted_record.c'),str(HERE/'test_trusted_record.c'),
                        '-lcrypto','-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
        (p/'stm32wbxx_ll_cortex.h').write_text(MOCK)
        (p/'stm32wb55_linker.h').write_text('extern char _stack_end, _stack_size;\n')
        (p/'core').mkdir()
        (p/'core/check.h').write_text('#include <assert.h>\n#define furi_check(x) assert(x)\n')
        (p/'test.c').write_text(TEST)
        exe=p/'hal'
        subprocess.run([*FLAGS, '-I',str(p),'-I',str(ROOT/'targets/furi_hal_include'),
                        str(HAL),str(p/'test.c'),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)

        # Compile the actual boot-stage validators with bounded FAT read doubles.
        update = (ROOT / 'targets/f7/src/update.c').read_text()
        helpers = update[update.index('static bool boot_read_exact('):
                         update.index('static bool flipper_update_load_stage(')]
        (p/'boot.c').write_text(r'''#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
typedef uint16_t UINT;
typedef struct { size_t remaining; unsigned calls; bool error; } FIL;
#define FR_OK 0
static int f_read(FIL* f, void* out, UINT want, UINT* got) {
    assert(want && want <= 4096);
    ++f->calls;
    if(f->error) return 1;
    *got = f->remaining < want ? (UINT)f->remaining : want;
    memset(out, 0xab, *got);
    f->remaining -= *got;
    return FR_OK;
}
''' + helpers + r'''
static void set_vector(uint8_t* img, uint32_t sp, uint32_t reset) {
    memcpy(img, &sp, 4); memcpy(img+4, &reset, 4);
}
int main(void) {
    const size_t lengths[] = {1, 7, 4095, 4096, 4097, 65535, 65536};
    for(unsigned i=0; i<sizeof(lengths)/sizeof(lengths[0]); ++i) {
        size_t n=lengths[i]; uint8_t* buf=malloc(n); assert(buf);
        FIL f={.remaining=n}; assert(boot_read_exact(&f,buf,n));
        assert(f.calls==(n+4095)/4096 && f.remaining==0 && buf[n-1]==0xab);
        f=(FIL){.remaining=n-1}; assert(!boot_read_exact(&f,buf,n));
        f=(FIL){.remaining=n,.error=true}; assert(!boot_read_exact(&f,buf,n));
        free(buf);
    }
    uint8_t img[128]={0}; const uint32_t base=0x20000000, top=0x20030000;
    set_vector(img,top,base+9); assert(boot_stage_layout_valid(img,sizeof(img),base,top,1024));
    assert(!boot_stage_layout_valid(img,9,base,top,1024));
    assert(!boot_stage_layout_valid(img,sizeof(img),base,top,top-base));
    assert(!boot_stage_layout_valid(img,sizeof(img),base,base,1024));
    assert(!boot_stage_layout_valid(img,top-base-1024+1,base,top,1024));
    set_vector(img,top-8,base+9); assert(!boot_stage_layout_valid(img,sizeof(img),base,top,1024));
    set_vector(img,top,base+8); assert(!boot_stage_layout_valid(img,sizeof(img),base,top,1024));
    set_vector(img,top,base+1); assert(!boot_stage_layout_valid(img,sizeof(img),base,top,1024));
    set_vector(img,top,base+127); assert(boot_stage_layout_valid(img,sizeof(img),base,top,1024));
    set_vector(img,top,base+129); assert(!boot_stage_layout_valid(img,sizeof(img),base,top,1024));
    puts("Boot stage: bounded reads, short/error reads, stack boundary and Thumb vector validation PASS");
}
''')
        exe = p/'boot'
        subprocess.run([*FLAGS, str(p/'boot.c'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

        # Real DFU parser, with in-memory storage and flash callback doubles.
        (p/'storage').mkdir()
        (p/'storage/storage.h').write_text(r'''#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
typedef struct { uint8_t* data; uint64_t size, pos, short_at; bool open; } File;
bool storage_file_is_open(File*);
bool storage_file_seek(File*, uint32_t, bool);
uint64_t storage_file_size(File*);
uint64_t storage_file_tell(File*);
size_t storage_file_read(File*, void*, size_t);
''')
        (p/'furi_hal.h').write_text(r'''#pragma once
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define furi_assert assert
#define BASE 0x08000000U
#define PAGE 4096U
size_t furi_hal_flash_get_page_size(void);
int16_t furi_hal_flash_get_page_number(size_t);
''')
        (p/'toolbox').mkdir()
        (p/'toolbox/crc32_calc.h').write_text(r'''#pragma once
#include "dfu_file.h"
uint32_t crc32_calc_file(File*, DfuPageTaskProgressCb, void*);
''')
        (p/'dfu.c').write_text(r'''#include "dfu_file.h"
#include <furi_hal.h>
#include <stdio.h>
#define END (BASE + 3*PAGE)
static unsigned writes;
static bool no_memory;
void* pvPortTryMalloc(size_t n, size_t reserve){assert(reserve==1024);return no_memory?NULL:malloc(n);}
bool storage_file_is_open(File* f){return f->open;}
uint64_t storage_file_size(File* f){return f->size;}
uint64_t storage_file_tell(File* f){return f->pos;}
bool storage_file_seek(File* f,uint32_t n,bool absolute){uint64_t pos=absolute?n:f->pos+n;if(pos>f->size)return false;f->pos=pos;return true;}
size_t storage_file_read(File* f,void* out,size_t n){if(f->pos>f->size)return 0;if(n>f->size-f->pos)n=f->size-f->pos;if(f->pos==f->short_at && n)n--;memcpy(out,f->data+f->pos,n);f->pos+=n;return n;}
size_t furi_hal_flash_get_page_size(void){return PAGE;}
int16_t furi_hal_flash_get_page_number(size_t addr){return addr>=BASE && addr<BASE+256*PAGE?(int16_t)((addr-BASE)/PAGE):-1;}
uint32_t crc32_calc_file(File* f,DfuPageTaskProgressCb cb,void* ctx){(void)f;(void)cb;(void)ctx;return UINT32_MAX;}
static bool addr(size_t a){return a>=BASE && a<END;}
static bool write_page(uint8_t page,const uint8_t* b,uint16_t n){assert(page<3 && b && n && n<=PAGE);writes++;return true;}
static void progress(uint8_t p,void* ctx){(void)ctx;assert(p<=100);}
static const DfuUpdateTask task={write_page,progress,addr,NULL};
static const DfuValidationParams params={0x483,0xdf11,0xffff};
static uint8_t bytes[3*PAGE+1024];
static uint32_t first, second, payload;
static File fixture(uint32_t a,uint32_t n,uint32_t b,uint32_t m){
    memset(bytes,0,sizeof(bytes));
    DfuPrefix prefix={.szSignature="DfuSe",.bVersion=1,.bTargets=1};
    TargetPrefix target={.szSignature="Target",.dwTargetSize=sizeof(ImageElementHeader)*2+n+m,.dwNbElements=2};
    uint32_t pos=sizeof(prefix)+sizeof(target); first=pos;
    ImageElementHeader e={a,n}; memcpy(bytes+pos,&e,sizeof(e));pos+=sizeof(e);payload=pos;pos+=n;
    second=pos;e=(ImageElementHeader){b,m};memcpy(bytes+pos,&e,sizeof(e));pos+=sizeof(e)+m;
    prefix.DFUImageSize=pos;memcpy(bytes,&prefix,sizeof(prefix));memcpy(bytes+sizeof(prefix),&target,sizeof(target));
    DfuSuffix suffix={.bcdDevice=0xffff,.idVendor=0x483,.idProduct=0xdf11,.bcdDFU=0x11a,.ucDfuSignature_U='U',.ucDfuSignature_F='F',.ucDfuSignature_D='D',.bLength=16};
    memcpy(bytes+pos,&suffix,sizeof(suffix));pos+=sizeof(suffix);
    return (File){bytes,pos,0,UINT64_MAX,true};
}
static void reject(File f){writes=0;assert(!dfu_file_process_targets(&task,&f,1));assert(writes==0);}
static void u32(uint32_t at,uint32_t value){memcpy(bytes+at,&value,4);}
int main(void){
    File f=fixture(BASE,PAGE+1,BASE+2*PAGE,PAGE);assert(dfu_file_validate_headers(&f,&params)==1);assert(dfu_file_validate_crc(&f,NULL,NULL));
    writes=0;assert(dfu_file_process_targets(&task,&f,1));assert(writes==3); /* exact upper flash boundary */
    f=fixture(BASE,1,BASE,1);reject(f); /* same erase page */
    f=fixture(BASE+PAGE,1,BASE,1);reject(f); /* out of order */
    f=fixture(BASE,1,END,1);reject(f); /* protected radio */
    f=fixture(BASE,1,BASE+PAGE+1,1);reject(f); /* unaligned */
    f=fixture(BASE,1,BASE+PAGE,1);u32(second+4,0);reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);u32(second+4,UINT32_MAX);reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);u32(second,0xfffff000U);u32(second+4,0x1001);reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);bytes[sizeof(DfuPrefix)]='X';reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);bytes[sizeof(DfuPrefix)+6]=1;reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);u32(sizeof(DfuPrefix)+offsetof(TargetPrefix,dwTargetSize),0);reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);u32(sizeof(DfuPrefix)+offsetof(TargetPrefix,dwNbElements),1);reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);u32(sizeof(DfuPrefix)+offsetof(TargetPrefix,dwNbElements),UINT32_MAX);reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);f.size--;reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);f.short_at=second;reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);f.short_at=payload;reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);no_memory=true;reject(f);no_memory=false;
    f=fixture(BASE,1,BASE+PAGE,1);bytes[f.size-8]='X';assert(!dfu_file_validate_headers(&f,&params));
    f=fixture(BASE,1,BASE+PAGE,1);bytes[10]=2;assert(!dfu_file_validate_headers(&f,&params));
    f=fixture(BASE,1,BASE+PAGE,1);f.size=1;assert(!dfu_file_validate_headers(&f,&params));reject(f);
    f=fixture(BASE,1,BASE+PAGE,1);f.size=UINT64_C(1)<<32;assert(!dfu_file_validate_headers(&f,&params));reject(f);
    puts("DFU parser: complete structural preflight, flash page boundaries, overlaps, short reads, target/suffix, allocation failure PASS");
}
''')
        exe=p/'dfu'
        dfu_dir=ROOT/'lib/update_util'
        subprocess.run([*FLAGS,'-fshort-enums','-I',str(p),'-I',str(dfu_dir),str(dfu_dir/'dfu_file.c'),str(p/'dfu.c'),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
