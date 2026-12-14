#include <stm32wb55_startup.h>
#include <stm32wb55_linker.h>
#include <stm32wbxx.h>
#include <update_util/weave_boot_layout.h>

/* CPU1 M4 démarre en MSI 4 MHz, RCC LL HAL modifie la clock */

uint32_t SystemCoreClock = 4000000UL;

/* Table prescaler AHB utilisée par RCC LL HAL */
const uint32_t AHBPrescTable[16UL] =
    {1UL, 3UL, 5UL, 1UL, 1UL, 6UL, 10UL, 32UL, 2UL, 4UL, 8UL, 16UL, 64UL, 128UL, 256UL, 512UL};
/* Table prescaler APB utilisée par RCC LL HAL */
const uint32_t APBPrescTable[8UL] = {0UL, 0UL, 0UL, 0UL, 1UL, 2UL, 3UL, 4UL};
/* Table plages MSI utilisée par RCC LL HAL */
const uint32_t MSIRangeTable[16UL] = {
    100000UL,
    200000UL,
    400000UL,
    800000UL,
    1000000UL,
    2000000UL,
    4000000UL,
    8000000UL,
    16000000UL,
    24000000UL,
    32000000UL,
    48000000UL,
    0UL,
    0UL,
    0UL,
    0UL}; /* Valeurs 0UL invalides */

/* Init MCU requise par convention ST HAL */
void SystemInit(void) {

#if defined(WEAVE_BOOT_FIRST_STAGE) && !defined(FURI_RAM_EXEC)
    SCB->VTOR = WEAVE_BOOT_APP_BASE;
#elif defined(VECT_TAB_SRAM) || (defined(WEAVE_BOOT_FIRST_STAGE) && defined(FURI_RAM_EXEC))
    /* Vector ISR vers SRAM */
    SCB->VTOR = SRAM1_BASE;
#else
    /* Vecteurs ISR vers 0x0, mappé flash 0x08000000 */
    SCB->VTOR = 0x0;
#endif

#if(__FPU_PRESENT == 1) && (__FPU_USED == 1)

    SCB->CPACR |=
        ((3UL << (10UL * 2UL)) | (3UL << (11UL * 2UL))); /* CP10/CP11 full access */
#endif

    RCC->CR |= RCC_CR_MSION;

    RCC->CFGR = 0x00070000U;

    RCC->CR &= (uint32_t)0xFAF6FEFBU;

    RCC->CSR &= (uint32_t)0xFFFFFFFAU;

    RCC->CRRCR &= (uint32_t)0xFFFFFFFEU;

    RCC->PLLCFGR = 0x22041000U;
#if defined(STM32WB55xx) || defined(STM32WB5Mxx)

    RCC->PLLSAI1CFGR = 0x22041000U;
#endif

    RCC->CR &= 0xFFFBFFFFU; //-V784

    RCC->CIER = 0x00000000;
}

void Default_Handler(void) {
    furi_crash("NotImplemented");
}

FURI_NAKED void Reset_Handler(void) {
    /* Reset MCU, SP/MSP déjà sur _stack_end */
    /* Depuis bootloader, réinitialiser SP vers _stack_end */
    /* Loader Furi aussi, mais origine de l'appel inconnue */
    asm volatile("ldr r0, =_stack_end");
    asm volatile("mov sp, r0");

    // Routine d'init chip ST
    SystemInit();

    memcpy((void*)&_sdata, &_sidata, &_edata - &_sdata);

    // Efface BSS
    memset((void*)&_sbss, 0x00, &_ebss - &_sbss);

    // Quirks Core2, efface la section MB_MEM2
    memset((void*)&_sMB_MEM2, 0x00, &_eMB_MEM2 - &_sMB_MEM2);

    // Init array libc
    __libc_init_array();

    // Notre main
    main();

    /* Retour de main interdit, capturer si présent */
    furi_crash("WhyExit?");
}

/** Type d'ISR */
typedef void (*element_t)(void);

/* Vecteurs init, stack end, 15 ISR non masquables, 63 masquables */

PLACE_IN_SECTION(".isr_vector")
const element_t reset_vector[] = {
    /* Sommet de la main stack */
    (element_t)&_stack_end,
    /* 15 ISR non masquables */
    Reset_Handler,
    NMI_Handler,
    HardFault_Handler,
    MemManage_Handler,
    BusFault_Handler,
    UsageFault_Handler,
    NULL,
    NULL,
    NULL,
    NULL,
    SVC_Handler,
    DebugMon_Handler,
    NULL,
    PendSV_Handler,
    SysTick_Handler,
    /* 63 ISR masquables */
    WWDG_IRQHandler,
    PVD_PVM_IRQHandler,
    TAMP_STAMP_LSECSS_IRQHandler,
    RTC_WKUP_IRQHandler,
    FLASH_IRQHandler,
    RCC_IRQHandler,
    EXTI0_IRQHandler,
    EXTI1_IRQHandler,
    EXTI2_IRQHandler,
    EXTI3_IRQHandler,
    EXTI4_IRQHandler,
    DMA1_Channel1_IRQHandler,
    DMA1_Channel2_IRQHandler,
    DMA1_Channel3_IRQHandler,
    DMA1_Channel4_IRQHandler,
    DMA1_Channel5_IRQHandler,
    DMA1_Channel6_IRQHandler,
    DMA1_Channel7_IRQHandler,
    ADC1_IRQHandler,
    USB_HP_IRQHandler,
    USB_LP_IRQHandler,
    C2SEV_PWR_C2H_IRQHandler,
    COMP_IRQHandler,
    EXTI9_5_IRQHandler,
    TIM1_BRK_IRQHandler,
    TIM1_UP_TIM16_IRQHandler,
    TIM1_TRG_COM_TIM17_IRQHandler,
    TIM1_CC_IRQHandler,
    TIM2_IRQHandler,
    PKA_IRQHandler,
    I2C1_EV_IRQHandler,
    I2C1_ER_IRQHandler,
    I2C3_EV_IRQHandler,
    I2C3_ER_IRQHandler,
    SPI1_IRQHandler,
    SPI2_IRQHandler,
    USART1_IRQHandler,
    LPUART1_IRQHandler,
    SAI1_IRQHandler,
    TSC_IRQHandler,
    EXTI15_10_IRQHandler,
    RTC_Alarm_IRQHandler,
    CRS_IRQHandler,
    PWR_SOTF_BLEACT_802ACT_RFPHASE_IRQHandler,
    IPCC_C1_RX_IRQHandler,
    IPCC_C1_TX_IRQHandler,
    HSEM_IRQHandler,
    LPTIM1_IRQHandler,
    LPTIM2_IRQHandler,
    LCD_IRQHandler,
    QUADSPI_IRQHandler,
    AES1_IRQHandler,
    AES2_IRQHandler,
    RNG_IRQHandler,
    FPU_IRQHandler,
    DMA2_Channel1_IRQHandler,
    DMA2_Channel2_IRQHandler,
    DMA2_Channel3_IRQHandler,
    DMA2_Channel4_IRQHandler,
    DMA2_Channel5_IRQHandler,
    DMA2_Channel6_IRQHandler,
    DMA2_Channel7_IRQHandler,
    DMAMUX1_OVR_IRQHandler,
};
