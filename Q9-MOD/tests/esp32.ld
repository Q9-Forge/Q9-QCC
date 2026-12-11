/* Layout of the module script written by Q9-OS kernel_esp32/modules.py. */
ENTRY(entry)
SECTIONS
{
    .text 0x400d0000 : AT(0) { KEEP(*(.head)) *(.literal* .text*) . = ALIGN(4); }
    .rodata (0x3f400000 + SIZEOF(.text)) : AT(SIZEOF(.text)) { *(.rodata*) . = ALIGN(4); }
    /DISCARD/ : { *(.eh_frame .comment .note.*) }
    .xtensa.info 0 : { *(.xtensa.info) }
    .xt.prop 0 : { *(.xt.prop*) }
    .xt.lit 0 : { *(.xt.lit*) }
}
