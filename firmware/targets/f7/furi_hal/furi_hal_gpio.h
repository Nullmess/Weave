#pragma once
#include "stdbool.h"
#include <stm32wbxx_ll_gpio.h>
#include <stm32wbxx_ll_system.h>
#include <stm32wbxx_ll_exti.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GPIO_NUMBER (16U)

/** Prototype du callback d'interruption */
typedef void (*GpioExtiCallback)(void* ctx);

/** Type d'interruption GPIO */
typedef struct {
    GpioExtiCallback callback;
    void* context;
} GpioInterrupt;

/** Modes GPIO */
typedef enum {
    GpioModeInput,
    GpioModeOutputPushPull,
    GpioModeOutputOpenDrain,
    GpioModeAltFunctionPushPull,
    GpioModeAltFunctionOpenDrain,
    GpioModeAnalog,
    GpioModeInterruptRise,
    GpioModeInterruptFall,
    GpioModeInterruptRiseFall,
    GpioModeEventRise,
    GpioModeEventFall,
    GpioModeEventRiseFall,
} GpioMode;

/** Modes pull GPIO */
typedef enum {
    GpioPullNo,
    GpioPullUp,
    GpioPullDown,
} GpioPull;

/** Modes vitesse GPIO */
typedef enum {
    GpioSpeedLow,
    GpioSpeedMedium,
    GpioSpeedHigh,
    GpioSpeedVeryHigh,
} GpioSpeed;

/** Fonctions alternatives GPIO */
typedef enum {
    GpioAltFn0MCO = 0, /*! < AF MCO */
    GpioAltFn0LSCO = 0, /*! < AF LSCO */
    GpioAltFn0JTMS_SWDIO = 0, /*! < AF JTMS-SWDIO */
    GpioAltFn0JTCK_SWCLK = 0, /*! < AF JTCK-SWCLK */
    GpioAltFn0JTDI = 0, /*! < AF JTDI */
    GpioAltFn0RTC_OUT = 0, /*! < AF RCT_OUT */
    GpioAltFn0JTD_TRACE = 0, /*! < AF JTDO-TRACESWO */
    GpioAltFn0NJTRST = 0, /*! < AF NJTRST */
    GpioAltFn0RTC_REFIN = 0, /*! < AF RTC_REFIN */
    GpioAltFn0TRACED0 = 0, /*! < AF TRACED0 */
    GpioAltFn0TRACED1 = 0, /*! < AF TRACED1 */
    GpioAltFn0TRACED2 = 0, /*! < AF TRACED2 */
    GpioAltFn0TRACED3 = 0, /*! < AF TRACED3 */
    GpioAltFn0TRIG_INOUT = 0, /*! < AF TRIG_INOUT */
    GpioAltFn0TRACECK = 0, /*! < AF TRACECK */
    GpioAltFn0SYS = 0, /*! < AF System */

    GpioAltFn1TIM1 = 1, /*! < AF TIM1 */
    GpioAltFn1TIM2 = 1, /*! < AF TIM2 */
    GpioAltFn1LPTIM1 = 1, /*! < AF LPTIM1 */

    GpioAltFn2TIM2 = 2, /*! < AF TIM2 */
    GpioAltFn2TIM1 = 2, /*! < AF TIM1 */

    GpioAltFn3SAI1 = 3, /*! < AF SAI1_CK1 */
    GpioAltFn3SPI2 = 3, /*! < AF SPI2 */
    GpioAltFn3TIM1 = 3, /*! < AF TIM1 */

    GpioAltFn4I2C1 = 4, /*! < AF I2C1 */
    GpioAltFn4I2C3 = 4, /*! < AF I2C3 */

    GpioAltFn5SPI1 = 5, /*! < AF SPI1 */
    GpioAltFn5SPI2 = 5, /*! < AF SPI2 */

    GpioAltFn6MCO = 6, /*! < AF MCO */
    GpioAltFn6LSCO = 6, /*! < AF LSCO */
    GpioAltFn6RF_DTB0 = 6, /*! < AF RF_DTB0 */
    GpioAltFn6RF_DTB1 = 6, /*! < AF RF_DTB1 */
    GpioAltFn6RF_DTB2 = 6, /*! < AF RF_DTB2 */
    GpioAltFn6RF_DTB3 = 6, /*! < AF RF_DTB3 */
    GpioAltFn6RF_DTB4 = 6, /*! < AF RF_DTB4 */
    GpioAltFn6RF_DTB5 = 6, /*! < AF RF_DTB5 */
    GpioAltFn6RF_DTB6 = 6, /*! < AF RF_DTB6 */
    GpioAltFn6RF_DTB7 = 6, /*! < AF RF_DTB7 */
    GpioAltFn6RF_DTB8 = 6, /*! < AF RF_DTB8 */
    GpioAltFn6RF_DTB9 = 6, /*! < AF RF_DTB9 */
    GpioAltFn6RF_DTB10 = 6, /*! < AF RF_DTB10 */
    GpioAltFn6RF_DTB11 = 6, /*! < AF RF_DTB11 */
    GpioAltFn6RF_DTB12 = 6, /*! < AF RF_DTB12 */
    GpioAltFn6RF_DTB13 = 6, /*! < AF RF_DTB13 */
    GpioAltFn6RF_DTB14 = 6, /*! < AF RF_DTB14 */
    GpioAltFn6RF_DTB15 = 6, /*! < AF RF_DTB15 */
    GpioAltFn6RF_DTB16 = 6, /*! < AF RF_DTB16 */
    GpioAltFn6RF_DTB17 = 6, /*! < AF RF_DTB17 */
    GpioAltFn6RF_DTB18 = 6, /*! < AF RF_DTB18 */
    GpioAltFn6RF_MISO = 6, /*! < AF RF_MISO */
    GpioAltFn6RF_MOSI = 6, /*! < AF RF_MOSI */
    GpioAltFn6RF_SCK = 6, /*! < AF RF_SCK */
    GpioAltFn6RF_NSS = 6, /*! < AF RF_NSS */

    GpioAltFn7USART1 = 7, /*! < AF USART1 */

    GpioAltFn8LPUART1 = 8, /*! < AF LPUART1 */
    GpioAltFn8IR = 8, /*! < AF IR */

    GpioAltFn9TSC = 9, /*! < AF TSC */

    GpioAltFn10QUADSPI = 10, /*! < AF QUADSPI */
    GpioAltFn10USB = 10, /*! < AF USB */

    GpioAltFn11LCD = 11, /*! < AF LCD */

    GpioAltFn12COMP1 = 12, /*! < AF COMP1 */
    GpioAltFn12COMP2 = 12, /*! < AF COMP2 */
    GpioAltFn12TIM1 = 12, /*! < AF TIM1 */

    GpioAltFn13SAI1 = 13, /*! < AF SAI1 */

    GpioAltFn14TIM2 = 14, /*! < AF TIM2 */
    GpioAltFn14TIM16 = 14, /*! < AF TIM16 */
    GpioAltFn14TIM17 = 14, /*! < AF TIM17 */
    GpioAltFn14LPTIM2 = 14, /*! < AF LPTIM2 */

    GpioAltFn15EVENTOUT = 15, /*! < AF EVENTOUT */

    GpioAltFnUnused = 16, /*! < valeur factice */
} GpioAltFn;

/** Structure GPIO */
typedef struct {
    GPIO_TypeDef* port;
    uint16_t pin;
} GpioPin;

/** Init GPIO version simple (gpio, mode) */
void furi_hal_gpio_init_simple(const GpioPin* gpio, const GpioMode mode);

/** Init GPIO version normale (gpio, mode, pull, speed) */
void furi_hal_gpio_init(
    const GpioPin* gpio,
    const GpioMode mode,
    const GpioPull pull,
    const GpioSpeed speed);

/** Init GPIO version étendue (+ alt_fn) */
void furi_hal_gpio_init_ex(
    const GpioPin* gpio,
    const GpioMode mode,
    const GpioPull pull,
    const GpioSpeed speed,
    const GpioAltFn alt_fn);

void furi_hal_gpio_add_int_callback(const GpioPin* gpio, GpioExtiCallback cb, void* ctx);

void furi_hal_gpio_enable_int_callback(const GpioPin* gpio);

void furi_hal_gpio_disable_int_callback(const GpioPin* gpio);

/** Supprime l'interruption (gpio) */
void furi_hal_gpio_remove_int_callback(const GpioPin* gpio);

/** Écrit le pin GPIO (gpio, state) */
static inline void furi_hal_gpio_write(const GpioPin* gpio, const bool state) {
    /* Écriture BSSR atomique */
    if(state == true) {
        gpio->port->BSRR = gpio->pin;
    } else {
        gpio->port->BSRR = (uint32_t)gpio->pin << GPIO_NUMBER;
    }
}

static inline void
    furi_hal_gpio_write_port_pin(GPIO_TypeDef* port, uint16_t pin, const bool state) {
    /* Écriture BSSR atomique */
    if(state == true) {
        port->BSRR = pin;
    } else {
        port->BSRR = pin << GPIO_NUMBER;
    }
}

static inline bool furi_hal_gpio_read(const GpioPin* gpio) {
    if((gpio->port->IDR & gpio->pin) != 0x00U) {
        return true;
    } else {
        return false;
    }
}

static inline bool furi_hal_gpio_read_port_pin(GPIO_TypeDef* port, uint16_t pin) {
    if((port->IDR & pin) != 0x00U) {
        return true;
    } else {
        return false;
    }
}

#ifdef __cplusplus
}
#endif
