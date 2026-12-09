#include <weave_dma_guard_i.h>
#include <assert.h>
#include <stdio.h>

DMA_TypeDef mock_dma[2]={{0},{1}};
DMA_Channel_TypeDef regs[2][7];
MockRcc rcc={7,0};
static uint32_t primask,ipsr,control;
static unsigned enables;
uint32_t __get_PRIMASK(void){return primask;}
uint32_t __get_IPSR(void){return ipsr;}
uint32_t __get_CONTROL(void){return control;}
void __disable_irq(void){primask=1;}
void __set_PRIMASK(uint32_t m){primask=m;}
void __DSB(void){}
void furi_hal_bus_enable(int b){(void)b;}
void furi_hal_bus_disable(int b){(void)b;}
void LL_DMA_EnableChannel(DMA_TypeDef* d,uint32_t ch){assert(primask&&ch>=1&&ch<=7);regs[d->d][ch-1].CCR|=1;enables++;}
static const uint32_t base=0x20010000U,size=4096U;
static void setup(unsigned d,unsigned c,uint32_t config,uint32_t pa,uint32_t ma,uint32_t n){
    regs[d][c]=(DMA_Channel_TypeDef){config,n,pa,ma};
}
static void deny(unsigned d,unsigned c){unsigned before=enables;if(weave_dma_try_enable(&mock_dma[d],c+1)){fprintf(stderr,"Unexpected allow: %u %u %08x %08x %08x %u\n",d,c,regs[d][c].CCR,regs[d][c].CPAR,regs[d][c].CMAR,regs[d][c].CNDTR);assert(0);}assert(!(regs[d][c].CCR&1)&&enables==before);}
int main(void){
    assert(!weave_dma_guard_acquire(base,0));assert(!weave_dma_guard_acquire(0xfffffff0U,64));
    assert(!weave_dma_guard_acquire(0x2002fff0U,64));
    control=1;assert(!weave_dma_guard_acquire(base,size));assert(!weave_dma_try_enable(DMA1,1));control=0;
    ipsr=14;assert(!weave_dma_guard_acquire(base,size));ipsr=0;
    rcc.C2AHB1ENR=1;assert(!weave_dma_guard_acquire(base,size));rcc.C2AHB1ENR=0;
    rcc.AHB1ENR=3;assert(!weave_dma_guard_acquire(base,size));rcc.AHB1ENR=7;
    for(unsigned d=0;d<2;++d)for(unsigned c=0;c<7;++c){
        /* Unknown enabled channel at admission must fail closed. */
        setup(d,c,1,0x40000000,base-4,4);assert(!weave_dma_guard_acquire(base,size));regs[d][c].CCR=0;
    }
    /* Existing authorized circular transfer is checked at its original full
       count, not its residual CNDTR. */
    setup(0,0,DMA_CCR_MINC|DMA_CCR_CIRC,0x40000000,base-4,8);
    assert(weave_dma_try_enable(DMA1,1));regs[0][0].CNDTR=1;
    assert(!weave_dma_guard_acquire(base,size));regs[0][0].CCR=0;
    setup(0,0,DMA_CCR_MINC|DMA_CCR_CIRC,0x40000000,base-8,8);
    assert(weave_dma_try_enable(DMA1,1));regs[0][0].CNDTR=1;
    assert(weave_dma_guard_acquire(base,size));assert(!weave_dma_guard_acquire(base,size));
    assert(weave_dma_guard_valid(base,size));assert(!weave_dma_guard_release(base+32,size));
    regs[0][0].CNDTR=8;assert(weave_dma_guard_valid(base,size));
    regs[0][0].CNDTR=9;assert(!weave_dma_guard_valid(base,size));regs[0][0].CNDTR=8;
    regs[0][0].CMAR=base;assert(!weave_dma_guard_valid(base,size));regs[0][0].CMAR=base-8;
    regs[0][0].CCR^=DMA_CCR_DIR;assert(!weave_dma_guard_valid(base,size));regs[0][0].CCR^=DMA_CCR_DIR;
    regs[0][0].CCR=0;
    for(unsigned d=0;d<2;++d)for(unsigned c=0;c<7;++c){
        setup(d,c,DMA_CCR_MINC,0x40000000,base-1,2);deny(d,c);
        setup(d,c,DMA_CCR_PINC|DMA_CCR_MEM2MEM,base-1,0x20020000,2);deny(d,c);
        setup(d,c,0,0x40000000,base,1);deny(d,c);
        setup(d,c,DMA_CCR_MSIZE,0x40000000,base+size,1);deny(d,c);
        setup(d,c,DMA_CCR_MINC|(2U<<DMA_CCR_MSIZE_Pos),0x40000000,0xfffffffcU,2);deny(d,c);
        setup(d,c,0,0x40000000,0x22000000U,1);deny(d,c);
        setup(d,c,0,0x40000000,0x00010000U,1);deny(d,c);
        setup(d,c,0,0x40020008U,base+size,1);deny(d,c);
        setup(d,c,0,0x40020800U,base+size,1);deny(d,c);
        setup(d,c,0,0x58000000U,base+size,1);deny(d,c);
        setup(d,c,0,0x40010000U,base+size,1);deny(d,c);
        setup(d,c,0,0x40000000,base+size,0);deny(d,c);
        setup(d,c,DMA_CCR_MINC|(2U<<DMA_CCR_MSIZE_Pos),0x40000000,base-4,1);
        assert(weave_dma_try_enable(&mock_dma[d],c+1));assert(weave_dma_guard_valid(base,size));regs[d][c].CCR=0;
        setup(d,c,0,0x40000000,base+size,32);
        primask=1;ipsr=15;assert(weave_dma_try_enable(&mock_dma[d],c+1)&&primask==1);ipsr=0;primask=0;
        assert(weave_dma_guard_valid(base,size));regs[d][c].CCR=0;
    }
    rcc.C2AHB1ENR=4;assert(!weave_dma_guard_valid(base,size));assert(!weave_dma_guard_release(base,size));rcc.C2AHB1ENR=0;
    setup(1,6,1,0x40000000,base,1);assert(!weave_dma_guard_valid(base,size));assert(!weave_dma_guard_release(base,size));regs[1][6].CCR=0;
    assert(weave_dma_guard_release(base,size));assert(!weave_dma_guard_valid(base,size));
    assert(!weave_dma_guard_release(base,size));assert(!primask);
    setup(0,0,0,0x40000000,base,1);assert(weave_dma_try_enable(DMA1,1));assert(!weave_dma_guard_acquire(base,size));regs[0][0].CCR=0;
    assert(weave_dma_guard_acquire(base,size));assert(weave_dma_guard_release(base,size));
    puts("DMA guard: 14 channels, full circular footprints, both endpoints, alias/overflow rejection, lease and clock checks PASS");
}
