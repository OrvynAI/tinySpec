/* APP_RAM_BASE is extracted from the matching Runtime ELF, never hand edited. */
ENTRY(app_main)
SECTIONS {
 .text APP_IROM : { *(.text .text.*) }
 .rodata APP_DROM : { *(.rodata .rodata.* .srodata .srodata.*) }
 .data APP_RAM_BASE : { *(.data .data.* .sdata .sdata.*) . = ALIGN(16); }
 .bss (NOLOAD) : { *(.bss .bss.* .sbss .sbss.* COMMON) . = ALIGN(16); }
 /DISCARD/ : { *(.comment .note.GNU-stack) }
}
