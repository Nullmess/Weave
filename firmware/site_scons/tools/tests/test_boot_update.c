#include "dfu_file.h"
#include "weave_boot_policy.h"
#include "weave_boot_first_stage.h"
#include "FreeRTOS.h"
#include "task.h"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fixture.h"

uint8_t otp[288];
__asm__(".globl _stack_size\n.set _stack_size,8192");
static unsigned writes, worker_calls, deletes, scheduler, control, irq, masked, ticks;
static bool oom, create_fail, no_run, mutate_after_preflight;
static jmp_buf suspended;
uint32_t __get_IPSR(void){return irq;}
uint32_t __get_CONTROL(void){return control;}
uint32_t __get_PRIMASK(void){return masked;}
uint32_t __get_BASEPRI(void){return 0;}
BaseType_t xTaskGetSchedulerState(void){return (BaseType_t)scheduler;}
unsigned uxTaskPriorityGet(TaskHandle_t h){(void)h;return 1;}
TaskHandle_t xTaskCreateStatic(void(*fn)(void*),const char* name,unsigned depth,void* job,unsigned prio,StackType_t* stack,StaticTask_t* volatile tcb){
    (void)name;(void)prio;(void)stack;assert(depth*sizeof(StackType_t)==8192U);worker_calls++;
    if(create_fail)return NULL;
    if(!no_run && setjmp(suspended)==0)fn(job);
    return tcb;
}
void vTaskSuspend(TaskHandle_t h){(void)h;longjmp(suspended,1);}
void vTaskDelete(TaskHandle_t h){assert(h);deletes++;}
void vTaskDelay(TickType_t n){ticks+=n;}
TickType_t xTaskGetTickCount(void){return ticks;}
void* pvPortTryMalloc(size_t n,size_t reserve){(void)reserve;return oom?NULL:malloc(n);}
void vPortFree(void* p){free(p);}
bool storage_file_is_open(File* f){return f!=NULL;}
uint64_t storage_file_size(File* f){return f->size;}
uint64_t storage_file_tell(File* f){return f->pos;}
bool storage_file_seek(File* f,uint32_t n,bool absolute){size_t at=absolute?n:f->pos+n;if(at>f->size)return false;f->pos=at;return true;}
size_t storage_file_read(File* f,void* out,size_t n){if(n>f->size-f->pos)n=f->size-f->pos;memcpy(out,f->data+f->pos,n);f->pos+=n;return n;}
size_t furi_hal_flash_get_base(void){return 0x08000000U;}
size_t furi_hal_flash_get_page_size(void){return 4096U;}
int16_t furi_hal_flash_get_page_number(size_t a){return (a>=0x08000000U && a<0x08100000U)?(int16_t)((a-0x08000000U)/4096U):-1;}
uint32_t crc32_calc_file(File* f,DfuPageTaskProgressCb cb,void* ctx){(void)f;(void)cb;(void)ctx;return UINT32_MAX;}
#ifdef WEAVE_BOOT_FIRST_STAGE
#define TEST_BASE WEAVE_BOOT_APP_BASE
#else
#define TEST_BASE WEAVE_BOOT_FLASH_BASE
#endif
static bool addr(size_t a){return a>=TEST_BASE && a<TEST_BASE+0x4000U;}
static bool write_page(uint8_t page,const uint8_t* p,uint16_t n){
    assert(page==writes+(TEST_BASE-WEAVE_BOOT_FLASH_BASE)/4096U && p && n==(writes==2?17:4096));writes++;return true;
}
static unsigned full_passes;
static void progress(uint8_t p,void* ctx){
    if(p==100 && ++full_passes==1 && mutate_after_preflight) ((File*)ctx)->data[293+4096]^=1;
}
static WeaveBootTable table(const uint8_t* p,size_t n){WeaveBootTable t={.size=n};memcpy(t.bytes,p,n);return t;}
int main(void){
    WeaveBootTable t=table(table1,sizeof(table1)), next=table(table2,sizeof(table2));
    assert(weave_boot_table_valid(&t)&&weave_boot_image_size(&t)==8192+17);
    memset(otp,255,sizeof(otp));assert(!weave_boot_table_authorized(&t));
    memcpy(otp,anchor1,sizeof(anchor1));assert(weave_boot_table_authorized(&t));
    assert(!weave_boot_table_authorized(&next));
#ifdef WEAVE_BOOT_FIRST_STAGE
    assert(weave_boot_installed_matches(&t,installed,sizeof(installed)));
    assert(!weave_boot_installed_matches(&t,installed,sizeof(installed)-1));
    assert(weave_boot_recovery_matches(&t,stage,sizeof(stage)));
    uint8_t metadata[WEAVE_BOOT_TABLE_SLOT_SIZE];
    for(size_t off=0;off<sizeof(metadata);off+=WEAVE_BOOT_PAGE_SIZE)
        assert(weave_boot_encode_table_page(&t,off,metadata+off));
    assert(metadata[0]==(uint8_t)t.size && metadata[1]==(uint8_t)(t.size>>8) && !metadata[2] && !metadata[3]);
    assert(!memcmp(metadata+4,t.bytes,t.size));
    for(size_t i=4+t.size;i<sizeof(metadata);i++)assert(metadata[i]==0xff);
    assert(!weave_boot_encode_table_page(&t,1,metadata));
    assert(!weave_boot_encode_table_page(&t,sizeof(metadata),metadata));
    WeaveBootTable restored=table(metadata+4,t.size);
    assert(weave_boot_table_authorized(&restored));
    restored.bytes[t.size-1]^=1;assert(!weave_boot_table_authorized(&restored));
    assert(!weave_boot_recovery_matches(&t,stage,sizeof(stage)-1));
    assert(!weave_boot_recovery_matches(&t,stage,WEAVE_BOOT_RECOVERY_MAX+1U));
    uint8_t image_copy[sizeof(installed)], stage_copy[sizeof(stage)];
    memcpy(image_copy,installed,sizeof(image_copy));
    for(size_t i=0;i<sizeof(image_copy);i+=137U){
        image_copy[i]^=1;assert(!weave_boot_installed_matches(&t,image_copy,sizeof(image_copy)));image_copy[i]^=1;
    }
    memcpy(stage_copy,stage,sizeof(stage_copy));stage_copy[400]^=1;
    assert(!weave_boot_recovery_matches(&t,stage_copy,sizeof(stage_copy)));
    t.bytes[6]='1';assert(!weave_boot_table_valid(&t)&&!weave_boot_table_authorized(&t));t.bytes[6]='2';
#endif
    assert(weave_boot_stage_matches(&t,stage,sizeof(stage)));
    assert(weave_boot_manifest_matches(&t,manifest,sizeof(manifest)));
    uint8_t modified[sizeof(manifest)];memcpy(modified,manifest,sizeof(modified));modified[0]^=1;
    assert(!weave_boot_manifest_matches(&t,modified,sizeof(modified)));
    assert(!weave_boot_stage_matches(&t,stage,sizeof(stage)-1));
    for(size_t i=0;i<t.size;i++){t.bytes[i]^=1;assert(!weave_boot_table_authorized(&t));t.bytes[i]^=1;}
    t.size--;assert(!weave_boot_table_valid(&t));t.size++;
    assert(!weave_boot_page_matches(&t,256,stage,sizeof(stage)));
    scheduler=1;assert(weave_boot_table_authorized(&t)&&worker_calls==1&&deletes==1);
    oom=true;assert(!weave_boot_table_authorized(&t));oom=false;
    create_fail=true;assert(!weave_boot_table_authorized(&t));create_fail=false;
    no_run=true;assert(!weave_boot_table_authorized(&t));no_run=false;
    irq=1;assert(!weave_boot_table_authorized(&t));irq=0;
    control=1;assert(!weave_boot_table_authorized(&t));control=0;
    masked=1;assert(!weave_boot_table_authorized(&t));masked=0;
    uint8_t data[sizeof(dfu_data)];memcpy(data,dfu_data,sizeof(data));
    File f={data,sizeof(data),0};DfuUpdateTask task={write_page,progress,addr,&f};
    DfuValidationParams params={0x483,0xdf11,0xffff};
    assert(dfu_file_validate_headers(&f,&params)==1);
    assert(!dfu_file_process_targets(&task,&f,1)&&writes==0);
    assert(dfu_file_process_authenticated(&task,&f,1,&t)&&writes==3);
    writes=0;data[293+4096]^=1;assert(!dfu_file_process_authenticated(&task,&f,1,&t)&&writes==0);
    data[293+4096]^=1;data[285+1]^=0x10;assert(!dfu_file_process_authenticated(&task,&f,1,&t)&&writes==0);data[285+1]^=0x10;
    mutate_after_preflight=true;full_passes=0;
    assert(!dfu_file_process_authenticated(&task,&f,1,&t)&&writes==1); /* only first authentic page was written */
    data[293+4096]^=1;mutate_after_preflight=false;writes=0;
    memcpy(otp+144,anchor2,sizeof(anchor2));assert(weave_boot_table_authorized(&next));
    assert(!dfu_file_process_authenticated(&task,&f,1,&t)&&writes==0);
    assert(!dfu_file_process_authenticated(&task,&f,1,&next)&&writes==0); /* old image under new table */
    otp[144+80]^=1;assert(!weave_boot_table_authorized(&next)&&!weave_boot_table_authorized(&t));
    puts("Authenticated CPU1 update: real Ed25519 OTP records, exact stage/manifest/pages, rollback, preflight, TOCTOU, worker failures PASS");
}
