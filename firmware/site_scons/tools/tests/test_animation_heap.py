#!/usr/bin/env python3
"""Host allocation-failure regression for the desktop SD animation cache."""
from pathlib import Path
import subprocess
import tempfile
import unittest

FIRMWARE = Path(__file__).resolve().parents[3]
SOURCE = FIRMWARE / 'applications/services/desktop/animations/animation_storage.c'


def function(source, signature):
    start = source.index(signature + ' {') if signature + ' {' in source else source.index(signature)
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


class AnimationHeap(unittest.TestCase):
    def test_partial_allocations_and_cleanup(self):
        source = SOURCE.read_text()
        # Compile the actual changed functions, not independent copies. The
        # storage and allocator below are deliberately small host doubles.
        funcs = '\n'.join(function(source, signature) for signature in (
            'static void* animation_try_alloc(size_t size)',
            'static void animation_storage_free_frames(BubbleAnimation* animation)',
            'static void animation_storage_free_bubbles(BubbleAnimation* animation)',
            'static void animation_storage_free_animation(BubbleAnimation** animation)',
            'static bool animation_storage_load_frames(',
        ))
        prefix = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#define WEAVE_ANIMATION_HEAP_RESERVE (120U * 1024U)
#define furi_assert assert
#define furi_check assert
#define FURI_CONST_ASSIGN(x,y) (_Generic((x), uint8_t: (void)(*(uint8_t*)(void*)&(x) = (y)), uint16_t: (void)(*(uint16_t*)(void*)&(x) = (y))))
#define FURI_CONST_ASSIGN_PTR(x,y) (*(void**)(void*)&(x) = (y))
#define MAX(a,b) ((a)>(b)?(a):(b))
#define ROUND_UP_TO(a,b) (((a)+(b)-1)/(b)*(b))
#define ANIMATION_DIR "/ext/dolphin"
#define TAG "test"
#define FSE_OK 0
#define FSAM_READ 0
#define FSOM_OPEN_EXISTING 0
static void log_stub(const char* tag,const char* fmt,...) {(void)tag;(void)fmt;}
#define FURI_LOG_E log_stub
#define FURI_LOG_I log_stub
typedef struct {const uint16_t width,height;const uint8_t frame_count,frame_rate;const uint8_t* const* frames;} Icon;
typedef struct FrameBubble {struct {const char* text;} bubble; const struct FrameBubble* next_bubble;} FrameBubble;
typedef struct {const FrameBubble* const* frame_bubble_sequences;uint8_t frame_bubble_sequences_count;const Icon icon_animation;const uint8_t* frame_order;uint8_t passive_frames,active_frames;} BubbleAnimation;
typedef struct {int unused;} Storage;
typedef struct {int unused;} File;
typedef struct {char text[128];} FuriString;
typedef struct {unsigned long long size;} FileInfo;
static int budget, outstanding, fail_read;
static void* pvPortTryMalloc(size_t n,size_t reserve) {
    assert(reserve==WEAVE_ANIMATION_HEAP_RESERVE);
    if(budget==0) return NULL;
    --budget; ++outstanding; return calloc(1,n);
}
static void counted_free(void* p){if(p){--outstanding;free(p);}}
#define free counted_free
static File* storage_file_alloc(Storage* s){(void)s;static File f;return &f;}
static void storage_file_free(File* f){(void)f;}
static FuriString str;
static FuriString* furi_string_alloc(void){return &str;}
static void furi_string_free(FuriString* s){(void)s;}
static void furi_string_printf(FuriString* s,const char* f,...){va_list ap;va_start(ap,f);vsnprintf(s->text,sizeof(s->text),f,ap);va_end(ap);}
static const char* furi_string_get_cstr(FuriString* s){return s->text;}
static int storage_common_stat(Storage* s,const char* p,FileInfo* f){(void)s;(void)p;f->size=128;return 0;}
static bool storage_file_open(File* f,const char* p,int a,int b){(void)f;(void)p;(void)a;(void)b;return true;}
static size_t storage_file_read(File* f,void* p,size_t n){(void)f;memset(p,0,n);return fail_read?0:n;}
static void storage_file_close(File* f){(void)f;}
'''
        suffix = r'''
int main(void){
    Storage storage={0}; uint32_t order[]={0,1,2};
    for(int limit=0;limit<5;limit++){
        budget=1; BubbleAnimation* a=animation_try_alloc(sizeof(*a)); assert(a);
        a->passive_frames=3; budget=limit;
        bool ok=animation_storage_load_frames(&storage,"x",a,order,128,64);
        assert(ok==(limit>=4));
        /* Also covers failure after frames were loaded, during metadata parse. */
        animation_storage_free_animation(&a); assert(!a && outstanding==0);
    }
    budget=10; BubbleAnimation* a=animation_try_alloc(sizeof(*a));
    a->passive_frames=3; fail_read=1;
    assert(!animation_storage_load_frames(&storage,"x",a,order,128,64));
    animation_storage_free_animation(&a); assert(!a && outstanding==0); fail_read=0;
    budget=10; a=animation_try_alloc(sizeof(*a));
    a->frame_bubble_sequences_count=3;
    a->frame_bubble_sequences=animation_try_alloc(3*sizeof(FrameBubble*));
    FrameBubble* b=animation_try_alloc(sizeof(*b));
    FrameBubble* c=animation_try_alloc(sizeof(*c));
    FURI_CONST_ASSIGN_PTR(a->frame_bubble_sequences[0],b);
    FURI_CONST_ASSIGN_PTR(a->frame_bubble_sequences[2],c);
    b->next_bubble=animation_try_alloc(sizeof(*b));
    b->bubble.text=animation_try_alloc(16);
    animation_storage_free_animation(&a); assert(!a && outstanding==0);
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            (path/'test.c').write_text(prefix+funcs+suffix)
            subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Werror',str(path/'test.c'),'-o',str(path/'test')],check=True)
            subprocess.run([str(path/'test')],check=True)


if __name__ == '__main__':
    unittest.main()
