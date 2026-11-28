#include <furi.h>
#include <furi_hal.h>
#include <flipper.h>
#include <alt_boot.h>
#include <update_util/update_operation.h>
#include <update_util/weave_boot_layout.h>

#define TAG "Main"

int32_t init_task(void* context) {
    UNUSED(context);

    // Flipper FURI HAL
    furi_hal_init();

    flipper_init();

    furi_background();

    return 0;
}

int main(void) {

    furi_init();

    // Flipper critical FURI HAL
    furi_hal_init_early();

    FuriThread* main_thread = furi_thread_alloc_ex("InitSrv", 1024, init_task, NULL);
    furi_thread_set_priority(main_thread, FuriThreadPriorityInit);

#ifdef FURI_RAM_EXEC
    /* Exécution RAM : interdire sleep */
    furi_hal_power_insomnia_enter();
#ifdef WEAVE_BOOT_FIRST_STAGE
    /* A verified recovery stage may be started with no surviving RTC state. */
    furi_hal_rtc_set_boot_mode(FuriHalRtcBootModeUpdate);
#endif
    furi_thread_start(main_thread);
#else
    furi_hal_light_sequence("RGB");

    /* Délai sampling bouton */
    furi_delay_ms(100);

    FuriHalRtcBootMode boot_mode = furi_hal_rtc_get_boot_mode();
#ifdef WEAVE_BOOT_FIRST_STAGE
    /* Only the independent authenticated recovery stage may boot alternate
     * code in this profile. Do not reset-loop while the left button is held. */
    if(boot_mode == FuriHalRtcBootModeDfu) {
        furi_hal_rtc_set_boot_mode(FuriHalRtcBootModeNormal);
        boot_mode = FuriHalRtcBootModeNormal;
    }
#else
    if(boot_mode == FuriHalRtcBootModeDfu || !furi_hal_gpio_read(&gpio_button_left)) {
        furi_hal_light_sequence("rgb WB");
        furi_hal_rtc_set_boot_mode(FuriHalRtcBootModeNormal);
        flipper_boot_dfu_exec();
        furi_hal_power_reset();
    } else
#endif
    if(boot_mode == FuriHalRtcBootModeUpdate) {
        furi_hal_light_sequence("rgb BR");
        // Do update
        flipper_boot_update_exec();

        /* Abandonner pour éviter bootloops */
        furi_hal_rtc_set_boot_mode(FuriHalRtcBootModeNormal);
        furi_hal_power_reset();
    } else if(!furi_hal_gpio_read(&gpio_button_up)) {
        furi_hal_light_sequence("rgb WR");
        flipper_boot_recovery_exec();
        furi_hal_power_reset();
    } else {
        furi_hal_light_sequence("rgb G");
        furi_thread_start(main_thread);
    }
#endif

    // Run Kernel
    furi_run();

    furi_crash("Kernel is Dead");
}

void Error_Handler(void) {
    furi_crash("ErrorHandler");
}

void abort(void) {
    furi_crash("AbortHandler");
}
