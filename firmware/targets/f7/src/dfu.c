#include <furi.h>
#include <furi_hal.h>
#include <flipper.h>
#include <alt_boot.h>
#include <update_util/weave_boot_layout.h>
#include <assets_icons.h>
#include <toolbox/compress.h>
#include <gui/canvas.h>
#include <gui/canvas_i.h>

void flipper_boot_dfu_show_splash(void) {

    Canvas* canvas = canvas_init();

    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontPrimary);

    canvas_draw_icon(canvas, 0, 64 - 50, &I_DFU_128x50);
    canvas_draw_str(canvas, 2, 8, "Update & Recovery Mode");
    canvas_draw_str(canvas, 2, 21, "DFU Started");
    canvas_commit(canvas);

    canvas_free(canvas);
}

void flipper_boot_dfu_exec(void) {
#ifdef WEAVE_BOOT_FIRST_STAGE
    /* The system ROM loader does not enforce the Weave OTP image policy. */
    return;
#else
    // Show DFU splashscreen
    flipper_boot_dfu_show_splash();

    /* Errata 2.2.9 : OPTVERR toujours actif après reset */
    WRITE_REG(FLASH->SR, FLASH_SR_OPTVERR);

    furi_hal_deinit_early();

    LL_SYSCFG_SetRemapMemory(LL_SYSCFG_REMAP_SYSTEMFLASH);
    // Jump
    furi_hal_switch(0x0);
#endif
}
