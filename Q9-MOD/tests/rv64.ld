/* Layout of Q9-OS kernel_riscv64/program.ld, reduced to what rv64_module.S needs. */
ENTRY(q9a_program_entry)
SECTIONS
{
    .image 0x58 : SUBALIGN(4) { KEEP(*(.text.start)) *(.text .text.*) }
    .data 0x10000000 : SUBALIGN(8) { *(.data .data.*) }
    .bss (NOLOAD) : { *(.bss .bss.*) }
}
