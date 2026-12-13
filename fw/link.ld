/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 */
OUTPUT_ARCH(riscv)
ENTRY(_start)

MEMORY
{
    RAM (rwx) : ORIGIN = 0x80000000, LENGTH = 0xFF000
}

SECTIONS
{
    .text : {
        KEEP(*(.text.vec))              /* 0x80000000: PicoRV32 reset vector */
        . = ORIGIN(RAM) + 0x80;         /* Ibex starts at boot_addr + 0x80 */
        *(.text.start) *(.text*) *(.rodata*) *(.srodata*)
    } > RAM
    .data : { *(.data*) *(.sdata*) } > RAM
    .bss  : { *(.bss*) *(.sbss*) *(COMMON) } > RAM
    _stack_top = ORIGIN(RAM) + LENGTH(RAM);
}
