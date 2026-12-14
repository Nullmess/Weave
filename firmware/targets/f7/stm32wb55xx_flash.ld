ENTRY(Reset_Handler)

/* Adresse la plus haute de la stack user mode */
_stack_end = 0x20030000;    /* Fin de RAM */
/* Erreur de link si heap et stack ne tiennent pas en RAM */
PROVIDE(_weave_exception_stack_size = 0x400);
_stack_size = _weave_exception_stack_size; /* Plus grand seulement pour le build MPU expérimental */

/* Image legacy à zéro, 1er stage relocalisé par le build, jamais legacy dans son slot */
PROVIDE(_weave_app_base = 0x08000000);
/* Réserve le slot CPU2/FUS réel, pas toute la Flash */
PROVIDE(_weave_cpu1_flash_end = 0x080D7000);
MEMORY {
    FLASH (rx)  : ORIGIN = _weave_app_base, LENGTH = _weave_cpu1_flash_end - _weave_app_base
    RAM1  (xrw) : ORIGIN = 0x20000008, LENGTH = 0x2FFF8
    RAM2A (xrw) : ORIGIN = 0x20030000, LENGTH = 10K
    RAM2B (xrw) : ORIGIN = 0x20038000, LENGTH = 10K
}

SECTIONS {
    /* Le code de startup va en premier dans FLASH */
    .isr_vector : {
        . = ALIGN(4);
        KEEP(*(.isr_vector)) /* Code de startup */
        . = ALIGN(4);
    } >FLASH

    /* Code programme et données vont en FLASH */
    .text : {
        . = ALIGN(4);
        *lib*.a:*(.text .text.*) /* Code des libs avant les apps */
        *(.text)           /* .text (code) */
        *(.text*)          /* .text* (code) */
        *(.glue_7)         /* Glue ARM vers Thumb */
        *(.glue_7t)        /* Glue Thumb vers ARM */
        *(.eh_frame)

        KEEP (*(.init))
        KEEP (*(.fini))

        . = ALIGN(4);
        _etext = .;        /* Symboles globaux en fin de code */
    } >FLASH

    /* Données constantes en FLASH */
    .rodata : {
        . = ALIGN(4);
        *(.rodata)         /* .rodata (constantes, chaînes) */
        *(.rodata*)        /* .rodata* (constantes, chaînes) */
        . = ALIGN(4);
    } >FLASH

    .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >FLASH
    .ARM : {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } >FLASH

    .preinit_array : {
        PROVIDE_HIDDEN (__preinit_array_start = .);
        KEEP (*(.preinit_array*))
        PROVIDE_HIDDEN (__preinit_array_end = .);
    } >FLASH
    .init_array : {
        PROVIDE_HIDDEN (__init_array_start = .);
        KEEP (*(SORT(.init_array.*)))
        KEEP (*(.init_array*))
        PROVIDE_HIDDEN (__init_array_end = .);
    } >FLASH
    .fini_array : {
        PROVIDE_HIDDEN (__fini_array_start = .);
        KEEP (*(SORT(.fini_array.*)))
        KEEP (*(.fini_array*))
        PROVIDE_HIDDEN (__fini_array_end = .);
    } >FLASH

    /* Utilisé par le startup pour init data */
    _sidata = LOADADDR(.data);

    /* Données initialisées en RAM, copie LMA après le code */
    .data : {
        . = ALIGN(4);
        _sdata = .;        /* Symbole global au début de data */
        *(.data)           /* .data */
        *(.data*)          /* .data* */
        *(*_DRIVER_CONTEXT)

        . = ALIGN(4);
        _edata = .;        /* Symbole global à la fin de data */
    } >RAM1 AT> FLASH

    /* Section de données non initialisées */
    . = ALIGN(4);
    .bss : {
        /* Utilisé par le startup pour init .bss */
        _sbss = .;         /* Symbole global au début de bss */
        __bss_start__ = _sbss;
        *(.bss)
        *(.bss*)
        *(COMMON)

        . = ALIGN(4);
        _ebss = .;         /* Symbole global à la fin de bss */
        __bss_end__ = _ebss;
    } >RAM1

    /* Section User_heap_stack, vérifie qu'il reste assez de RAM */
    /* DSECT, voir doc TI special section types */
    ._user_heap_stack(DSECT) : {
        . = ALIGN(8);
        __heap_start__ = .;
        . = ORIGIN(RAM1) + LENGTH(RAM1) - _stack_size;
        __heap_end__ = .;
        . = . + _stack_size;
        . = ALIGN(8);
    } >RAM1

    /* Espace Flash libre, pour stockage interne */
    .free_flash(DSECT) : {
        __free_flash_start__ = .;
        . = ORIGIN(FLASH) + LENGTH(FLASH);
    } >FLASH

    /* Retire les infos des libs standard */
    /DISCARD/ : {
        libc.a ( * )
        libm.a ( * )
        libgcc.a ( * )
    }

    .ARM.attributes 0       : { *(.ARM.attributes) }
    ._sram2a_start          : { . = ALIGN(4); __sram2a_start__ = .; } >RAM2A
    MAPPING_TABLE (NOLOAD)  : { *(MAPPING_TABLE) } >RAM2A
    MB_MEM1 (NOLOAD)        : { *(MB_MEM1) } >RAM2A
    MB_MEM2 (NOLOAD)        : { _sMB_MEM2 = . ; *(MB_MEM2) ; _eMB_MEM2 = . ; } >RAM2A
    ._sram2a_free           : { . = ALIGN(4); __sram2a_free__ = .; } >RAM2A
    ._sram2b_start          : { . = ALIGN(4); __sram2b_start__ = .; } >RAM2B

    /* Règles debug par défaut de ld */

    /* Sections debug stabs */
    .stab          0 : { *(.stab) }
    .stabstr       0 : { *(.stabstr) }
    .stab.excl     0 : { *(.stab.excl) }
    .stab.exclstr  0 : { *(.stab.exclstr) }
    .stab.index    0 : { *(.stab.index) }
    .stab.indexstr 0 : { *(.stab.indexstr) }
    .comment       0 : { *(.comment) }
    .gnu.build.attributes : { *(.gnu.build.attributes .gnu.build.attributes.*) }
    /* Sections debug DWARF, symboles relatifs au début (base 0) */
    /* DWARF 1 */
    .debug          0 : { *(.debug) }
    .line           0 : { *(.line) }
    /* Extensions GNU DWARF 1 */
    .debug_srcinfo  0 : { *(.debug_srcinfo) }
    .debug_sfnames  0 : { *(.debug_sfnames) }
    /* DWARF 1.1 et 2 */
    .debug_aranges  0 : { *(.debug_aranges) }
    .debug_pubnames 0 : { *(.debug_pubnames) }
    /* DWARF 2 */
    .debug_info     0 : { *(.debug_info .gnu.linkonce.wi.*) }
    .debug_abbrev   0 : { *(.debug_abbrev) }
    .debug_line     0 : { *(.debug_line .debug_line.* .debug_line_end) }
    .debug_frame    0 : { *(.debug_frame) }
    .debug_str      0 : { *(.debug_str) }
    .debug_loc      0 : { *(.debug_loc) }
    .debug_macinfo  0 : { *(.debug_macinfo) }
    /* Extensions SGI/MIPS DWARF 2 */
    .debug_weaknames 0 : { *(.debug_weaknames) }
    .debug_funcnames 0 : { *(.debug_funcnames) }
    .debug_typenames 0 : { *(.debug_typenames) }
    .debug_varnames  0 : { *(.debug_varnames) }
    /* DWARF 3 */
    .debug_pubtypes 0 : { *(.debug_pubtypes) }
    .debug_ranges   0 : { *(.debug_ranges) }
    /* DWARF 5 */
    .debug_addr     0 : { *(.debug_addr) }
    .debug_line_str 0 : { *(.debug_line_str) }
    .debug_loclists 0 : { *(.debug_loclists) }
    .debug_macro    0 : { *(.debug_macro) }
    .debug_names    0 : { *(.debug_names) }
    .debug_rnglists 0 : { *(.debug_rnglists) }
    .debug_str_offsets 0 : { *(.debug_str_offsets) }
    .debug_sup      0 : { *(.debug_sup) }
    .note.gnu.arm.ident 0 : { KEEP (*(.note.gnu.arm.ident)) }
    /DISCARD/ : { *(.note.GNU-stack) *(.gnu_debuglink) *(.gnu.lto_*) }
}
