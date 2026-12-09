ENTRY(Reset_Handler)
MEMORY {
    FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 32K
    RAM (rw) : ORIGIN = 0x2002B000, LENGTH = 12K
}
_stack_top = 0x20030000;
SECTIONS {
    .vectors : { KEEP(*(.vectors)) } > FLASH
    .text : { *(.text .text.*) *(.rodata .rodata.*) . = ALIGN(4); } > FLASH
    .ARM.exidx : { *(.ARM.exidx*) } > FLASH
    .data : { _data_start = .; *(.data .data.*) . = ALIGN(4); _data_end = .; } > RAM AT> FLASH
    _data_load = LOADADDR(.data);
    .bss (NOLOAD) : { _bss_start = .; *(.bss .bss.*) *(COMMON) . = ALIGN(4); _bss_end = .; } > RAM
    /DISCARD/ : { *(.comment) *(.note*) *(.ARM.attributes) }
}
ASSERT(_bss_end <= 0x2002E000, "Boot scratch overlaps exception stack")
ASSERT(LOADADDR(.data) + SIZEOF(.data) <= 0x08008000, "Boot exceeds protected Flash region")
