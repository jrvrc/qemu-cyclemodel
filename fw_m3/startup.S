/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 */
    .syntax unified
    .cpu cortex-m3
    .thumb

    .section .vectors
    .word _stack_top
    .word Reset_Handler
    .rept 14
    .word Default_Handler
    .endr

    .text
    .thumb_func
    .global Default_Handler
Default_Handler:
    b    Default_Handler

    .thumb_func
    .global Reset_Handler
Reset_Handler:
    ldr  r0, =_stack_top
    mov  sp, r0
    bl   main
    ldr  r0, =0x2000FFF0    /* end-of-run marker: plugin stops driving virtual time */
    mvn  r1, #0
    str  r1, [r0]
    movs r0, #0x18          /* semihosting SYS_EXIT */
    ldr  r1, =0x20026       /* ADP_Stopped_ApplicationExit */
    bkpt 0xab
1:  b    1b
