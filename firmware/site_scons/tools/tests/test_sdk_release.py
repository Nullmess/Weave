#!/usr/bin/env python3
"""SDK packaging regression using the actual bundle_sdk method and synthetic files.
The fixture is NOT a compiled SDK; no artifact from this test is published.
"""
import ast
import csv
import json
import os
from pathlib import Path
import sys
import subprocess
import tempfile
import types
import unittest
import zipfile

TOOLS = Path(__file__).resolve().parents[1]
ROOT = TOOLS.parents[1]
sys.path.insert(0, str(TOOLS))
from release_asset import package_sdk, validate_sdk, PackageError
from build_all import filenames, validate_files, VERSION


def bundle_function():
    # Load the actual method without pulling SCons' unrelated dependencies.
    tree = ast.parse((TOOLS/'sconsdist.py').read_text())
    cls = next(n for n in tree.body if isinstance(n, ast.ClassDef) and n.name=='Main')
    method = next(n for n in cls.body if isinstance(n, ast.FunctionDef) and n.name=='bundle_sdk')
    scope = dict(zipfile=zipfile, json=json, walk=os.walk, basename=os.path.basename,
                 join=os.path.join, relpath=os.path.relpath,
                 fg=types.SimpleNamespace(boldgreen=lambda s:s))
    exec(compile(ast.Module(body=[method],type_ignores=[]),str(TOOLS/'sconsdist.py'),'exec'),scope)
    return scope['bundle_sdk']


class SdkTest(unittest.TestCase):
    def test_bundle_and_publish(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp); paths={}
            def write(name, data):
                path=p/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data);return str(path)
            # Only the ELF header is meaningful; this is a structural test fixture.
            elf=bytearray(64);elf[:6]=b'\x7fELF\x01\x01';elf[18:20]=b'\x28\x00'
            paths['firmware.elf']=write('firmware.elf',elf)
            paths['full.bin']=write('full.bin',b'fixture')
            paths['update.dir']=str(p/'update')
            write('update/update.fuf',b'fixture')
            paths['sdk_headers.dir']=str(p/'sdk_headers')
            write('sdk_headers/sdk.opts',json.dumps({'hardware':'7'}).encode())
            write('sdk_headers/f7_sdk/targets/f7/api_symbols.csv',(ROOT/'targets/f7/api_symbols.csv').read_bytes())
            paths['lib.dir']=str(p/'lib');write('lib/libtest.a',b'fixture')
            # Source directory really is named tools, reproducing the previous bug.
            paths['scripts.dir']=str(p/'site_scons/tools')
            for name in ['ufbt/SConstruct','ufbt/site_tools/ufbt_state.py','runfap.py','toolchain/fbtenv.sh']:
                write('site_scons/tools/'+name,(TOOLS/name).read_bytes())
            dist=p/'dist';dist.mkdir()
            src=dist/f'weave-f7-sdk-{VERSION}.zip'
            fake=types.SimpleNamespace(_dist_components=paths,target='f7',flavor='C',
                  args=types.SimpleNamespace(version=VERSION),
                  logger=types.SimpleNamespace(info=lambda _:None),
                  get_dist_path=lambda name:str(dist/name),get_dist_file_name=lambda *_:src.name)
            bundle_function()(fake)
            with zipfile.ZipFile(src) as z:
                self.assertIn('scripts/ufbt/SConstruct',z.namelist())
                self.assertFalse(any(n.startswith('tools/') for n in z.namelist()))
                self.assertEqual(json.loads(z.read('components.json'))['components']['scripts.dir'],'scripts')
                self.assertIn(b'scripts/ufbt/site_tools',z.read('scripts/ufbt/SConstruct'))
            validate_sdk(src,VERSION)
            dest=package_sdk(dist,p/'release',VERSION)
            self.assertEqual(dest.name,filenames(VERSION)['sdk'])
            validate_files(dest.parent,VERSION,('sdk',))
            old=dest.read_bytes()
            bad=p/'bad.zip'
            with zipfile.ZipFile(src) as inp, zipfile.ZipFile(bad,'w') as out:
                for item in inp.infolist():
                    contents=inp.read(item)
                    if item.filename=='components.json':
                        m=json.loads(contents);m['components']['scripts.dir']='tools';contents=json.dumps(m).encode()
                    out.writestr(item,contents)
            bad.replace(src)
            with self.assertRaises(PackageError):package_sdk(dist,dest.parent,VERSION)
            self.assertEqual(dest.read_bytes(),old)
            self.assertFalse(dest.with_suffix('.zip.tmp').exists())
            print('SDK canonical scripts path, ABI manifest, publication, invalid layout rejection and previous asset preservation: PASS')

    def test_compact_logs_and_flash_guard(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)
            source=p/'logs.c'
            source.write_text(r'''
#define _ATTRIBUTE(x) __attribute__(x)
#include "log.h"
#include <assert.h>
static unsigned calls;
void furi_log_print_format(FuriLogLevel level, const char* tag, const char* format, ...) {
    (void)level; (void)tag; (void)format; ++calls;
}
void furi_log_print_raw_format(FuriLogLevel level, const char* format, ...) {
    (void)level; (void)format; ++calls;
}
int main(void) {
    unsigned value=7;
    FURI_LOG_E("tag", "error %u", value);
    FURI_LOG_W("tag", "warning %u", value);
    FURI_LOG_I("tag", "info %u", value);
    FURI_LOG_D("tag", "WEAVE_DEBUG_TEST_MARKER %u", value);
    FURI_LOG_T("tag", "WEAVE_TRACE_TEST_MARKER %u", value);
    FURI_LOG_RAW_D("WEAVE_RAW_DEBUG_TEST_MARKER %u", value);
    FURI_LOG_RAW_T("WEAVE_RAW_TRACE_TEST_MARKER %u", value);
#ifdef WEAVE_COMPACT_LOGS
    assert(calls==3);
#else
    assert(calls==7);
#endif
    return 0;
}
''')
            for compact in (False, True):
                binary=p/('compact' if compact else 'normal')
                # Compile separately to keep calls observable, including marker strings.
                subprocess.run(['gcc','-std=gnu11','-Os','-Wall','-Wextra','-Werror',
                    '-fno-inline','-fno-ipa-cp','-fno-ipa-sra',
                    *(['-DWEAVE_COMPACT_LOGS'] if compact else []),
                    '-I',str(ROOT/'furi/core'),str(source),'-o',str(binary)],check=True)
                subprocess.run([str(binary)],check=True)
        # Execute the actual layout guard without needing embedded packaging dependencies.
        tree=ast.parse((TOOLS/'update.py').read_text())
        cls=next(n for n in tree.body if isinstance(n,ast.ClassDef) and n.name=='Main')
        method=next(n for n in cls.body if isinstance(n,ast.FunctionDef) and n.name=='layout_check')
        names={'FLASH_BASE','FLASH_PAGE_SIZE','MIN_GAP_PAGES','UPDATER_SIZE_THRESHOLD'}
        scope={}
        for assignment in cls.body:
            if isinstance(assignment,ast.Assign) and isinstance(assignment.targets[0],ast.Name) and assignment.targets[0].id in names:
                exec(compile(ast.Module(body=[assignment],type_ignores=[]),'update.py','exec'),scope)
        exec(compile(ast.Module(body=[method],type_ignores=[]),'update.py','exec'),scope)
        messages=[]
        fixture=types.SimpleNamespace(**{k:scope[k] for k in names},logger=types.SimpleNamespace(info=messages.append,warning=messages.append))
        check=scope['layout_check']
        budget=0x080D7000-fixture.FLASH_BASE
        self.assertTrue(check(fixture,1000,budget-4096,0x080D7000))
        self.assertFalse(check(fixture,1000,budget+1,0x080D7000))
        self.assertFalse(check(fixture,1000,885860,0x080D7000))
        self.assertTrue(any('C1 budget' in message for message in messages))
        print('Compact release log policy and C2 overlap refusal: PASS')

    def test_loader_heap_allocation(self):
        # Compile the production allocation functions with a synthetic free list.
        # This is not a FreeRTOS scheduler or hardware heap test.
        heap=(ROOT/'furi/core/memmgr_heap.c').read_text()
        allocator=heap[heap.index('static void* heap_malloc('):heap.index('void vPortFree(')]
        elf=(ROOT/'lib/flipper_application/elf/elf_file.c').read_text()
        aligned=elf[elf.index('static void* elf_try_section_alloc('):elf.index('static ELFLoadSectionResult\n    elf_load_section_data')]
        fixture=r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
typedef struct Block { struct Block* pxNextFreeBlock; size_t xBlockSize; } BlockLink_t;
#define portBYTE_ALIGNMENT 8U
#define portBYTE_ALIGNMENT_MASK 7U
#define heapMINIMUM_BLOCK_SIZE (sizeof(BlockLink_t)*2U)
#define heapADD_WILL_OVERFLOW(a,b) ((a)>SIZE_MAX-(b))
#define heapSUBTRACT_WILL_UNDERFLOW(a,b) ((a)<(b))
#define FLAG ((size_t)1<<(sizeof(size_t)*8U-1U))
#define heapBLOCK_SIZE_IS_VALID(n) (!((n)&FLAG))
#define heapALLOCATE_BLOCK(p) ((p)->xBlockSize|=FLAG)
#define heapPROTECT_BLOCK_POINTER(p) (p)
#define heapVALIDATE_BLOCK_POINTER(p) assert((uint8_t*)(p)>=arena && (uint8_t*)(p)<arena+sizeof(arena))
#define mtCOVERAGE_TEST_MARKER() ((void)0)
#define FURI_IS_IRQ_MODE() false
#define furi_crash(msg) abort()
#define furi_check(x,msg) assert(x)
#define configASSERT(x) assert(x)
#define configUSE_MALLOC_FAILED_HOOK 0
#define vTaskSuspendAll() ((void)0)
#define xTaskResumeAll() 0
static _Alignas(64) uint8_t arena[16384];
static const size_t xHeapStructSize=sizeof(BlockLink_t);
static BlockLink_t xStart,*pxEnd;
static size_t xFreeBytesRemaining,xMinimumEverFreeBytesRemaining,xNumberOfSuccessfulAllocations;
static void prvHeapInit(void){abort();}
static void memmgr_heap_init(void){abort();}
static void traceMALLOC(void* p,size_t n){assert(p&&n);}
static void fixture(size_t a,size_t b){
    memset(arena,0x99,sizeof(arena));
    BlockLink_t* p=(void*)arena;BlockLink_t* q=(void*)(arena+8192);
    pxEnd=(void*)(arena+16320);*pxEnd=(BlockLink_t){0};
    *p=(BlockLink_t){q,a};*q=(BlockLink_t){pxEnd,b};
    xStart=(BlockLink_t){p,0};xFreeBytesRemaining=xMinimumEverFreeBytesRemaining=a+b;
    xNumberOfSuccessfulAllocations=0;
}
'''
        cases=r'''
int main(void){
    fixture(4096,1024);
    void* p=pvPortTryMalloc(500,1024);assert(p==arena+8192+sizeof(BlockLink_t));
    assert(xStart.pxNextFreeBlock==(void*)arena && xStart.pxNextFreeBlock->xBlockSize==4096);
    for(size_t i=0;i<500;i++)assert(((uint8_t*)p)[i]==0);
    assert(xNumberOfSuccessfulAllocations==1);
    size_t free=xFreeBytesRemaining;
    assert(!pvPortTryMalloc(7000,1024)&&xFreeBytesRemaining==free);
    assert(!pvPortTryMalloc(SIZE_MAX,1024)&&xFreeBytesRemaining==free);
    assert(!pvPortTryMalloc(0,1024)&&xFreeBytesRemaining==free);
    fixture(4096,1024);assert(!pvPortTryMalloc(4000,1500));
    assert(xFreeBytesRemaining==5120&&xNumberOfSuccessfulAllocations==0);
    fixture(4096,1024);p=pvPortMalloc(500);assert(p==arena+sizeof(BlockLink_t));
    fixture(4096,2048);p=elf_try_section_alloc(3500,64);
    assert(p&&((uintptr_t)p%64)==0&&((void**)p)[-1]==arena+sizeof(BlockLink_t));
    for(size_t i=0;i<3500;i++)assert(((uint8_t*)p)[i]==0);
    assert(xFreeBytesRemaining>=1024);
    fixture(4096,512);assert(!elf_try_section_alloc(4000,64));
    fixture(4096,2048);assert(!elf_try_section_alloc(1,3));
    assert(!elf_try_section_alloc(SIZE_MAX,64));
    p=elf_try_section_alloc(32,0);assert(p&&((uintptr_t)p%sizeof(void*))==0);
    puts("FAP heap: best fit, first-fit compatibility, reserve, alignment, overflow and OOM PASS");
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            source=Path(tmp)/'heap.c';binary=Path(tmp)/'heap'
            source.write_text(fixture+allocator+aligned+cases)
            subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                            '-fno-pie','-no-pie',str(source),'-o',str(binary)],check=True)
            subprocess.run([str(binary)],check=True)

    def test_verified_elf_reads(self):
        # Exercise the production readers, ELF header validation and fixed-size
        # section read with a mutable file fixture and real OpenSSL SHA-256.
        elf=(ROOT/'lib/flipper_application/elf/elf_file.c').read_text()
        reader=elf[elf.index('static bool elf_file_range('):elf.index('static bool elf_read_symbol(')]
        open_fn=elf[elf.index('static bool elf_file_open_internal('):elf.index('ElfLoadSectionTableResult elf_file_load_section_table(')]
        section=elf[elf.index('static ElfProcessSectionResult elf_find_unique_section('):elf.index('ElfProcessSectionResult elf_process_section(')]
        fixture=r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <sys/types.h>
#include <openssl/evp.h>
#include "elf.h"
#define MIN(a,b) ((a)<(b)?(a):(b))
#define ELF_NAME_BUFFER_LEN 32
#define ELF_VERIFY_BLOCK 1024U
#define ELF_VERIFY_MAX_FILE (512U*1024U)
#define SECTION_OFFSET(e,n) ((e)->section_table+(n)*sizeof(Elf32_Shdr))
#define FSAM_READ 0
#define FSOM_OPEN_EXISTING 0
typedef enum {ElfProcessSectionResultNotFound,ElfProcessSectionResultCannotProcess,ElfProcessSectionResultSuccess} ElfProcessSectionResult;
typedef struct {uint8_t data[2500];size_t size,pos;} File;
typedef struct {File* fd; uint32_t file_size,verified_block; bool verification_failed;
 uint8_t* verification; size_t sections_count; off_t section_table,section_table_strings,symbol_table_strings,entry;
 uint32_t section_table_strings_size,symbol_table_strings_size;} ELFFile;
typedef struct {char s[1100];} FuriString;
static FuriString* furi_string_alloc(void){return calloc(1,sizeof(FuriString));}
static void furi_string_free(FuriString* s){free(s);}
static void furi_string_reset(FuriString* s){s->s[0]=0;}
static void furi_string_cat(FuriString* s,const char* t){assert(strlen(s->s)+strlen(t)<sizeof(s->s));strcat(s->s,t);}
static int furi_string_cmp(FuriString* s,const char* t){return strcmp(s->s,t);}
static bool storage_file_open(File* f,const char* p,int a,int b){(void)p;(void)a;(void)b;f->pos=0;return true;}
static uint64_t storage_file_size(File* f){return f->size;}
static uint64_t storage_file_tell(File* f){return f->pos;}
static bool storage_file_seek(File* f,uint32_t p,bool start){assert(start);if(p>f->size)return false;f->pos=p;return true;}
static size_t storage_file_read(File* f,void* dst,size_t n){n=MIN(n,f->size-f->pos);memcpy(dst,f->data+f->pos,n);f->pos+=n;return n;}
static bool oom;
static void* pvPortTryMalloc(size_t n,size_t r){assert(r==1024);return oom?NULL:malloc(n);}
typedef EVP_MD_CTX* mbedtls_sha256_context;
static void mbedtls_sha256_init(mbedtls_sha256_context* c){*c=EVP_MD_CTX_new();assert(*c);}
static int mbedtls_sha256_starts(mbedtls_sha256_context* c,int is224){assert(!is224);return EVP_DigestInit_ex(*c,EVP_sha256(),NULL)==1?0:1;}
static int mbedtls_sha256_update(mbedtls_sha256_context* c,const uint8_t* p,size_t n){return EVP_DigestUpdate(*c,p,n)==1?0:1;}
static int mbedtls_sha256_finish(mbedtls_sha256_context* c,uint8_t* out){unsigned n=0;return EVP_DigestFinal_ex(*c,out,&n)==1&&n==32?0:1;}
static void mbedtls_sha256_free(mbedtls_sha256_context* c){EVP_MD_CTX_free(*c);}
static int mbedtls_sha256(const uint8_t* p,size_t n,uint8_t* out,int is224){assert(!is224);unsigned d=0;return EVP_Digest(p,n,out,&d,EVP_sha256(),NULL)==1&&d==32?0:1;}
'''
        cases=r'''
static void reset(ELFFile* e,File* f){free(e->verification);*e=(ELFFile){.fd=f};}
int main(void){
 File f={.size=2500}; ELFFile e={.fd=&f};
 Elf32_Ehdr h={0}; memcpy(h.e_ident,ELFMAG,SELFMAG); h.e_ident[EI_CLASS]=ELFCLASS32;
 h.e_ident[EI_DATA]=ELFDATA2LSB;h.e_ident[EI_VERSION]=EV_CURRENT;h.e_machine=EM_ARM;
 h.e_version=EV_CURRENT;h.e_ehsize=sizeof(h);h.e_shentsize=sizeof(Elf32_Shdr);
 h.e_shoff=64;h.e_shnum=3;h.e_shstrndx=1;memcpy(f.data,&h,sizeof(h));
 const char names[]="\0.shstrtab\0.fapmeta\0";
 Elf32_Shdr sh[3]={{0},{.sh_name=1,.sh_type=SHT_STRTAB,.sh_offset=400,.sh_size=sizeof(names)},
    {.sh_name=11,.sh_type=SHT_PROGBITS,.sh_offset=1010,.sh_size=85}};
 memcpy(f.data+64,sh,sizeof(sh));memcpy(f.data+400,names,sizeof(names));
 for(size_t i=0;i<85;i++)f.data[1010+i]=(uint8_t)i;
 uint8_t digest[32],out[85];assert(mbedtls_sha256(f.data,f.size,digest,0)==0);
 assert(elf_file_open_verified(&e,"x",digest));assert(elf_file_read_section(&e,".fapmeta",out,sizeof(out)));
 assert(out[84]==84 && out[0]==0);assert(!elf_file_read_section(&e,".fapmeta",out,84));
 assert(elf_file_range(100,99,1)&&!elf_file_range(100,99,2)&&!elf_file_range(100,UINT32_MAX,2));
 reset(&e,&f);assert(elf_file_open_verified(&e,"x",digest));
 assert(storage_file_seek(&f,2100,true));f.data[2100]^=1;assert(elf_read(&e,out,1)==0&&e.verification_failed);
 f.data[2100]^=1;assert(elf_read(&e,out,1)==0);reset(&e,&f);
 assert(elf_file_open_verified(&e,"x",digest));assert(storage_file_seek(&f,1010,true));
 assert(elf_read(&e,out,1)==1&&out[0]==0);f.data[1010]=0xff;
 assert(storage_file_seek(&f,1010,true));assert(elf_read(&e,out,1)==1&&out[0]==0); /* cached original */
 assert(storage_file_seek(&f,2100,true));assert(elf_read(&e,out,1)==1);
 assert(storage_file_seek(&f,1010,true));assert(!elf_read(&e,out,1));f.data[1010]=0;
 reset(&e,&f);digest[0]^=1;assert(!elf_file_open_verified(&e,"x",digest)&&e.verification_failed&&!e.verification);
 digest[0]^=1;reset(&e,&f);oom=true;assert(!elf_file_open_verified(&e,"x",digest)&&!e.verification);oom=false;
 reset(&e,&f);assert(elf_file_open(&e,"x"));
 e.symbol_table_strings=400;e.symbol_table_strings_size=sizeof(names);FuriString n={0};assert(elf_read_symbol_name(&e,11,&n)&&!strcmp(n.s,".fapmeta"));
 sh[2].sh_size=86;memcpy(f.data+64,sh,sizeof(sh));assert(!elf_file_read_section(&e,".fapmeta",out,sizeof(out)));
 sh[2].sh_size=85;sh[2].sh_offset=UINT32_MAX;memcpy(f.data+64,sh,sizeof(sh));assert(!elf_file_read_section(&e,".fapmeta",out,sizeof(out)));
 sh[2].sh_offset=1010;sh[2].sh_name=sizeof(names);memcpy(f.data+64,sh,sizeof(sh));assert(!elf_file_read_section(&e,".fapmeta",out,sizeof(out)));
 reset(&e,&f);h.e_shoff=UINT32_MAX;memcpy(f.data,&h,sizeof(h));assert(!elf_file_open(&e,"x"));
 reset(&e,&f);h.e_shoff=64;h.e_ident[EI_CLASS]=ELFCLASS64;memcpy(f.data,&h,sizeof(h));assert(!elf_file_open(&e,"x"));
 reset(&e,&f);puts("Verified ELF: exact section reads, mutable SD rejection, cached snapshot, wrong digest, OOM, header/range guards PASS");
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            src=Path(tmp)/'verified.c'; exe=Path(tmp)/'verified'
            src.write_text(fixture+reader+open_fn+section+cases)
            subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                '-fno-sanitize-recover=all','-no-pie','-I',str(ROOT/'lib/flipper_application/elf'),str(src),'-lcrypto','-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)

    def test_symbol_hashes(self):
        sys.path.insert(0,str(TOOLS/'fbt/sdk'))
        from hashes import gnu_sym_hash
        with (ROOT/'targets/f7/api_symbols.csv').open() as stream:
            rows=list(csv.DictReader(stream))
        entries=[r for r in rows if r['entry'] in ('Function','Variable')]
        with (Path(__file__).parent/'api_v3.csv').open() as stream:
            previous=list(csv.DictReader(stream))
        current={tuple(sorted(r.items())) for r in rows}
        self.assertTrue(all(tuple(sorted(r.items())) in current for r in previous))
        with (Path(__file__).parent/'api_v4.csv').open() as stream:
            v4=list(csv.DictReader(stream))
        self.assertTrue(all(tuple(sorted(r.items())) in current for r in v4))
        print(f'Previous Weave ABI signatures retained: v3={len(previous)}, v4={len(v4)}')
        names=[r['name'] for r in entries]
        self.assertEqual(len(names),len(set(names)))
        hashes=[gnu_sym_hash(n) for n in names]
        self.assertEqual(len(hashes),len(set(hashes)))
        print(f'SDK {len(entries)} symbols: no duplicate names or GNU hash collisions')

if __name__=='__main__':unittest.main(verbosity=2)
