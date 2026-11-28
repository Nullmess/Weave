#!/usr/bin/env python3
"""Run the actual named-section scanner and FAP preload/map state machine with host doubles."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
elf = (ROOT/'lib/flipper_application/elf/elf_file.c').read_text()
app = (ROOT/'lib/flipper_application/flipper_application.c').read_text()
scanner = elf[elf.index('static ElfProcessSectionResult elf_find_unique_section('):elf.index('\nELFFileLoadStatus elf_file_load_sections(')]
preload = app[app.index('static FlipperApplicationPreloadStatus\n    flipper_application_load('):app.index('\n/* Parse headers')]
mapper = app[app.index('FlipperApplicationLoadStatus flipper_application_map_to_memory('):app.index('\nstatic int32_t flipper_application_thread(')]
prelude = r'''
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <elf.h>
#include "update_path_policy.h"
typedef struct {const char* name;} FuriString;
static FuriString str;
static FuriString* furi_string_alloc(void){return &str;}
static void furi_string_free(FuriString* s){(void)s;}
static void furi_string_reset(FuriString* s){s->name="";}
static int furi_string_cmp(FuriString* s,const char* n){return strcmp(s->name,n);}
typedef enum {ElfProcessSectionResultNotFound,ElfProcessSectionResultCannotProcess,ElfProcessSectionResultSuccess} ElfProcessSectionResult;
typedef struct {int dummy;} File;
typedef struct {const char* name; Elf32_Shdr h; bool bad;} Section;
typedef struct {bool verification_failed; void* verification; size_t sections_count; File* fd; Section sec[6];} ELFFile;
typedef bool(ElfProcessSection)(File*,size_t,size_t,void*);
static unsigned reads,callbacks;
static bool elf_read_section(ELFFile* e,size_t i,Elf32_Shdr* h,FuriString* name){if(e->sec[i].bad)return false;*h=e->sec[i].h;name->name=e->sec[i].name;return true;}
static bool storage_file_seek(File* f,size_t off,bool abs){(void)f;(void)off;return abs;}
static size_t elf_read(ELFFile* e,void* out,size_t n){(void)e;reads++;memset(out,0,n);return n;}
static bool assets(File* f,size_t o,size_t n,void* c){(void)f;(void)o;(void)n;(void)c;callbacks++;return true;}
'''
app_stubs = r'''
typedef enum {FlipperApplicationPreloadStatusSuccess,FlipperApplicationPreloadStatusInvalidFile,FlipperApplicationPreloadStatusNotEnoughMemory,FlipperApplicationPreloadStatusInvalidManifest} FlipperApplicationPreloadStatus;
typedef enum {ElfLoadSectionTableResultSuccess,ElfLoadSectionTableResultError,ElfLoadSectionTableResultNoMemory} ElfLoadSectionTableResult;
typedef enum {ELFFileLoadStatusSuccess,ELFFileLoadStatusMissingImports,ELFFileLoadStatusUnspecifiedError} ELFFileLoadStatus;
typedef enum {FlipperApplicationLoadStatusSuccess,FlipperApplicationLoadStatusUnspecifiedError,FlipperApplicationLoadStatusMissingImports} FlipperApplicationLoadStatus;
typedef struct {char name[8]; int has_icon; int stack_size;} Manifest;
typedef struct {ELFFile* elf; Manifest manifest; bool preload_attempted,ready_to_map,mapped; int state;} FlipperApplication;
typedef struct {const char* path;} FlipperApplicationPreloadAssetsContext;
static bool valid=true,plugin=true; static unsigned loads,maps,adds; static ELFFileLoadStatus map_result;
static bool elf_file_open(ELFFile* e,const char* p){(void)e;(void)p;return true;}
static bool elf_file_open_verified(ELFFile* e,const char* p,const uint8_t* x){(void)x;e->verification=e;return elf_file_open(e,p);}
static bool flipper_application_is_plugin(FlipperApplication* a){(void)a;return plugin;}
static FlipperApplicationPreloadStatus flipper_application_validate_manifest(FlipperApplication* a){(void)a;return valid?FlipperApplicationPreloadStatusSuccess:FlipperApplicationPreloadStatusInvalidManifest;}
static ElfLoadSectionTableResult elf_file_load_section_table(ELFFile* e){(void)e;loads++;return ElfLoadSectionTableResultSuccess;}
#define flipper_application_process_assets_section assets
#define furi_check(x) assert(x)
static ELFFileLoadStatus elf_file_load_sections(ELFFile* e){(void)e;maps++;return map_result;}
static void elf_file_init_debug_info(ELFFile* e,int* s){(void)e;*s=1;}
static void flipper_application_list_add_app(FlipperApplication* a){(void)a;adds++;}
'''
main = r'''
static Section section(const char* n,unsigned size){return (Section){n,{.sh_type=SHT_PROGBITS,.sh_size=size},false};}
int main(void){
    ELFFile e={.sections_count=3,.sec={[1]=section(".fapmeta",sizeof(Manifest)),[2]=section(".fapassets",8)}};
    Manifest m; size_t total=0; uint8_t bytes[2];
    assert(!elf_file_read_verified_slice(&e,".fapassets",0,bytes,2,&total));
    assert(elf_file_read_section(&e,".fapmeta",&m,sizeof(m))&&reads==1);
    e.sec[2]=section(".fapmeta",sizeof(m));
    assert(!elf_file_read_section(&e,".fapmeta",&m,sizeof(m))&&reads==1);
    e.sec[2].bad=true;
    assert(elf_process_section(&e,".missing",assets,NULL)==ElfProcessSectionResultCannotProcess);
    e.sec[2]=section(".fapassets",8);
    e.verification=&e;
    assert(elf_file_read_verified_slice(&e,".fapassets",6,bytes,2,&total)&&total==8);
    assert(!elf_file_read_verified_slice(&e,".fapassets",7,bytes,2,&total));
    assert(!elf_file_read_verified_slice(&e,".fapassets",SIZE_MAX,bytes,2,&total));
    assert(elf_process_section(&e,".fapassets",assets,NULL)==ElfProcessSectionResultCannotProcess&&!callbacks);
    e.verification=NULL;
    e.sec[2].h.sh_type=SHT_NOBITS;
    assert(elf_process_section(&e,".fapassets",assets,NULL)==ElfProcessSectionResultCannotProcess);
    e.sec[2]=section(".fapassets",8);
    FlipperApplication a={.elf=&e};
    valid=false;
    assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidManifest&&!loads&&!callbacks);
    valid=true;
    assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidFile);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusUnspecifiedError&&!maps);
    a=(FlipperApplication){.elf=&e};
    assert(flipper_application_load(&a,"x",false,NULL)==FlipperApplicationPreloadStatusSuccess);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusUnspecifiedError&&!maps);
    a=(FlipperApplication){.elf=&e};
    assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusSuccess&&loads==1&&callbacks==1);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusSuccess&&maps==1&&adds==1);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusUnspecifiedError&&maps==1);
    a=(FlipperApplication){.elf=&e}; e.sec[2]=section(".weaveiso",8);
    assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusInvalidFile&&loads==1);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusUnspecifiedError&&maps==1);
    e.sec[2]=section(".fapassets",8);
    a=(FlipperApplication){.elf=&e}; map_result=ELFFileLoadStatusMissingImports;
    assert(flipper_application_load(&a,"x",true,NULL)==FlipperApplicationPreloadStatusSuccess);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusMissingImports);
    assert(flipper_application_map_to_memory(&a)==FlipperApplicationLoadStatusUnspecifiedError&&maps==2&&adds==1);
    const char* bad[]={"", ".", "..", "../x", "x/y", "x\\y", "x:foo", "x.", "x ", " x", "x\n", "x*", "x?", "x|"};
    for(size_t i=0;i<sizeof(bad)/sizeof(*bad);i++) assert(!update_path_component_valid(bad[i],strlen(bad[i])));
    const char* good[]={"update.fuf", "flipper-z-f7-update.bin", "radio stack.bin", ".fupdate"};
    for(size_t i=0;i<sizeof(good)/sizeof(*good);i++) assert(update_path_component_valid(good[i],strlen(good[i])));
    assert(update_path_absolute_valid("/update/weave-1.0.4/update.fuf"));
    assert(!update_path_absolute_valid("/update/../update.fuf"));
    assert(!update_path_absolute_valid("/update//update.fuf"));
    assert(!update_path_absolute_valid("/update/"));
    assert(!update_path_absolute_valid("update.fuf"));
    puts("FAP lifecycle, unique ELF sections and update path policy PASS");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp); c=p/'test.c'; exe=p/'test'
    c.write_text(prelude+scanner+app_stubs+preload+mapper+main)
    subprocess.run(['gcc','-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie','-I',str(ROOT/'lib/update_util'),str(c),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
