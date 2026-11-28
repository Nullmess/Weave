#include <stm32wbxx.h>
#include <mbedtls/sha256.h>
#include <string.h>
#include "weave_boot_first_stage.h"
#include "weave_otp_anchor.h"
#include "boot_config.h"

_Static_assert(sizeof(size_t) == 4U, "Flash table length is uint32_t");
_Static_assert(sizeof(WeaveBootTable) <= WEAVE_BOOT_TABLE_SLOT_SIZE, "Table slot too small");
_Static_assert(BOOT_OTP_OFFSET >= 128U && BOOT_OTP_OFFSET % 8U == 0U &&
    BOOT_OTP_SIZE >= WEAVE_OTP_ANCHOR_RECORD_SIZE &&
    BOOT_OTP_SIZE % WEAVE_OTP_ANCHOR_RECORD_SIZE == 0U &&
    BOOT_OTP_OFFSET + BOOT_OTP_SIZE <= 1024U, "Explicit reserved OTP window required");
static const uint8_t root[] = BOOT_ROOT_KEY;
static const uint8_t scope[] = BOOT_SCOPE;
_Static_assert(sizeof(root) == 32U && sizeof(scope) == 32U, "Key and scope must be 32 bytes");
static WeaveBootTable recovery_table;
extern uint8_t _data_start[], _data_end[], _data_load[], _bss_start[], _bss_end[];
extern uint32_t _stack_top;

__attribute__((noreturn)) static void halt(void) {
    __disable_irq();
    for(;;) __WFI();
}

/* Require the protected reset verifier to cover pages 0..7. This checks
 * necessary local configuration, not immunity to destructive reprovisioning
 * or a hostile CPU2. Never modify any option byte here. */
static bool wrp_covers(uint32_t wrp) {
    return (wrp & 0xffU) == 0U && ((wrp >> 16U) & 0xffU) >= 7U;
}
static bool boot_hardware_ready(void) {
    const uint32_t optr = FLASH->OPTR;
    const uint32_t rdp = optr & FLASH_OPTR_RDP;
    return FLASH_SIZE == 1024U * 1024U && rdp != 0xAAU &&
        !(optr & FLASH_OPTR_nSWBOOT0) && (optr & FLASH_OPTR_nBOOT0) &&
        (wrp_covers(FLASH->WRP1AR) || wrp_covers(FLASH->WRP1BR)) &&
        (FLASH->CR & FLASH_CR_LOCK) && (FLASH->CR & FLASH_CR_OPTLOCK);
}
static size_t app_available(void) {
    const uint32_t pages = (FLASH->SFR & FLASH_SFR_SFSA) >> FLASH_SFR_SFSA_Pos;
    const uintptr_t end = WEAVE_BOOT_FLASH_BASE + pages * WEAVE_BOOT_PAGE_SIZE;
    return end > WEAVE_BOOT_APP_BASE && end <= WEAVE_BOOT_FLASH_END ?
        end - WEAVE_BOOT_APP_BASE : 0U;
}
static bool authorize(const WeaveBootTable* table) {
    uint8_t digest[32];
    return weave_boot_table_valid(table) &&
        mbedtls_sha256(table->bytes, table->size, digest, 0) == 0 &&
        weave_otp_anchor_verify_digest((const volatile uint8_t*)(OTP_AREA_BASE + BOOT_OTP_OFFSET),
            BOOT_OTP_SIZE, scope, root, digest) == WeaveTrustOk;
}

/* Called after all verification, with no stack access after changing MSP. */
__attribute__((naked, noreturn)) static void branch_to(uint32_t sp, uint32_t entry) {
    __asm volatile("msr msp, r0\n"
                   "dsb\n"
                   "isb\n"
                   "cpsie i\n"
                   "bx r1\n");
}
__attribute__((noreturn)) static void handoff(uint32_t base) {
    const uint32_t* vector = (const uint32_t*)base;
    SysTick->CTRL = 0U;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
    for(unsigned i = 0; i < 2U; ++i) {
        NVIC->ICER[i] = UINT32_MAX;
        NVIC->ICPR[i] = UINT32_MAX;
    }
    SCB->VTOR = base;
    __set_BASEPRI(0U);
    __set_CONTROL(0U);
    __DSB(); __ISB();
    branch_to(vector[0], vector[1]);
}

/* Dedicated recovery transport: USART1 PB6/PB7, 115200 8N1, no DMA. It can
 * receive only an OTP-authorized table and its exact signed RAM updater.
 * The established updater, not this verifier, programs CPU1 Flash. */
static bool uart_open(void) {
    RCC->CR |= RCC_CR_HSION;
    for(unsigned n = 0; !(RCC->CR & RCC_CR_HSIRDY); ++n) if(n == 1000000U) return false;
    RCC->AHB2ENR |= RCC_AHB2ENR_GPIOBEN;
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
    (void)RCC->APB2ENR;
    RCC->APB2RSTR |= RCC_APB2RSTR_USART1RST;
    RCC->APB2RSTR &= ~RCC_APB2RSTR_USART1RST;
    RCC->CCIPR = (RCC->CCIPR & ~RCC_CCIPR_USART1SEL) | RCC_CCIPR_USART1SEL_1;
    GPIOB->AFR[0] = (GPIOB->AFR[0] & 0x00ffffffU) | 0x77000000U;
    GPIOB->MODER = (GPIOB->MODER & ~(15U << 12U)) | (10U << 12U);
    GPIOB->OTYPER &= ~((1U << 6U) | (1U << 7U));
    GPIOB->PUPDR = (GPIOB->PUPDR & ~(15U << 12U)) | (4U << 12U); /* RX pull-up */
    USART1->BRR = 139U; /* HSI16 / 115200, oversampling 16 */
    USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;
    for(unsigned n = 0; (USART1->ISR & (USART_ISR_TEACK | USART_ISR_REACK)) !=
                        (USART_ISR_TEACK | USART_ISR_REACK); ++n) if(n == 1000000U) return false;
    return true;
}
static bool uart_put(uint8_t byte) {
    for(unsigned n = 0; !(USART1->ISR & USART_ISR_TXE_TXFNF); ++n) if(n == 1000000U) return false;
    USART1->TDR = byte;
    return true;
}
static bool uart_get(uint8_t* byte) {
    /* Bounded per-byte polling; a lost connection returns to recovery sync. */
    for(unsigned n = 0; n < 4000000U; ++n) {
        const uint32_t status = USART1->ISR;
        if(status & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) {
            USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
            if(status & USART_ISR_RXNE_RXFNE) (void)USART1->RDR;
            return false;
        }
        if(status & USART_ISR_RXNE_RXFNE) { *byte = (uint8_t)USART1->RDR; return true; }
    }
    return false;
}
static bool uart_read(uint8_t* data, size_t length) {
    while(length--) if(!uart_get(data++)) return false;
    return true;
}
static uint32_t word(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8U | (uint32_t)p[2] << 16U | (uint32_t)p[3] << 24U;
}
static void uart_close(void) {
    for(unsigned n = 0; !(USART1->ISR & USART_ISR_TC); ++n) if(n == 1000000U) halt();
    USART1->CR1 = 0U;
    RCC->APB2RSTR |= RCC_APB2RSTR_USART1RST;
    RCC->APB2RSTR &= ~RCC_APB2RSTR_USART1RST;
    RCC->APB2ENR &= ~RCC_APB2ENR_USART1EN;
    RCC->CCIPR &= ~RCC_CCIPR_USART1SEL;
    GPIOB->MODER |= 15U << 12U;
    GPIOB->PUPDR &= ~(15U << 12U);
}
__attribute__((noreturn)) static void recover(void) {
    static const uint8_t magic[8] = {'W','V','R','C','V','2',0,0};
    if(!uart_open()) halt();
    uint8_t* stage = (uint8_t*)WEAVE_BOOT_RAM_BASE;
    for(;;) {
        /* Host sends only after READY; header, table and stage are separately
         * acknowledged so signing verification cannot cause an RX overrun. */
        uint8_t header[16];
        if(!uart_put(0x52U)) halt(); /* READY */
        if(!uart_read(header, sizeof(header)) || memcmp(header, magic, 8U)) continue;
        const size_t table_len = word(header + 8U), stage_len = word(header + 12U);
        if(table_len < WEAVE_BOOT_HEADER_SIZE || table_len > WEAVE_BOOT_MAX_TABLE ||
           stage_len < WEAVE_BOOT_VECTOR_WORDS * 4U + 2U || stage_len > WEAVE_BOOT_RECOVERY_MAX) continue;
        recovery_table.size = table_len;
        if(!uart_put(0x06U)) halt();
        if(!uart_read(recovery_table.bytes, table_len) || !authorize(&recovery_table) ||
           weave_boot_image_size(&recovery_table) > app_available()) { uart_put(0x15U); continue; }
        if(!uart_put(0x06U)) halt();
        if(!uart_read(stage, stage_len) || !weave_boot_recovery_matches(&recovery_table, stage, stage_len)) {
            memset(stage, 0, stage_len);
            uart_put(0x15U);
            continue;
        }
        /* Recheck the OTP authorization immediately before execution. */
        if(!authorize(&recovery_table)) { memset(stage, 0, stage_len); uart_put(0x15U); continue; }
        if(!uart_put(0x06U)) halt();
        uart_close();
        handoff(WEAVE_BOOT_RAM_BASE);
    }
}

__attribute__((used, noreturn)) static void boot_reset(void) {
    SCB->VTOR = WEAVE_BOOT_FLASH_BASE;
    memcpy(_data_start, _data_load, (uintptr_t)_data_end - (uintptr_t)_data_start);
    memset(_bss_start, 0, (uintptr_t)_bss_end - (uintptr_t)_bss_start);
    if(!boot_hardware_ready()) halt();
    /* No untrusted DMA master may modify the candidate RAM stage or table. */
    const DMA_Channel_TypeDef* channels[] = {DMA1_Channel1,DMA1_Channel2,DMA1_Channel3,
        DMA1_Channel4,DMA1_Channel5,DMA1_Channel6,DMA1_Channel7,DMA2_Channel1,DMA2_Channel2,
        DMA2_Channel3,DMA2_Channel4,DMA2_Channel5,DMA2_Channel6,DMA2_Channel7};
    RCC->AHB1ENR |= RCC_AHB1ENR_DMA1EN | RCC_AHB1ENR_DMA2EN;
    (void)RCC->AHB1ENR;
    for(unsigned i = 0; i < sizeof(channels)/sizeof(channels[0]); ++i)
        if(channels[i]->CCR & DMA_CCR_EN) halt();
    RCC->AHB1ENR &= ~(RCC_AHB1ENR_DMA1EN | RCC_AHB1ENR_DMA2EN);
    const WeaveBootTable* installed = (const WeaveBootTable*)WEAVE_BOOT_TABLE_BASE;
    if(authorize(installed) && weave_boot_installed_matches(installed,
          (const uint8_t*)WEAVE_BOOT_APP_BASE, app_available())) handoff(WEAVE_BOOT_APP_BASE);
    recover();
}
__attribute__((naked, noreturn)) void Reset_Handler(void) {
    __asm volatile("cpsid i\nldr r0, =_stack_top\nmsr msp, r0\nb boot_reset\n");
}
__attribute__((used, section(".vectors"))) const uintptr_t boot_vectors[WEAVE_BOOT_VECTOR_WORDS] = {
    [0] = (uintptr_t)&_stack_top, [1] = (uintptr_t)Reset_Handler,
    [2 ... WEAVE_BOOT_VECTOR_WORDS-1] = (uintptr_t)halt,
};
