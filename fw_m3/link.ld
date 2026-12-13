/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 */
/* Linker script for QEMU mps2-an385 (Cortex-M3): code RAM at 0x0, data RAM at 0x20000000. */
OUTPUT_ARCH(arm)
ENTRY(Reset_Handler)

MEMORY
{
    CODE (rx)  : ORIGIN = 0x00000000, LENGTH = 0x100000
    RAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 0xF000
}

SECTIONS
{
    .text : {
        KEEP(*(.vectors))
        *(.text*) *(.rodata*)
        . = ALIGN(4);
    } > CODE
    .data : { *(.data*) } > RAM      /* loaded straight to RAM by QEMU's ELF loader */
    .bss  : { *(.bss*) *(COMMON) } > RAM
    _stack_top = ORIGIN(RAM) + LENGTH(RAM);
}
