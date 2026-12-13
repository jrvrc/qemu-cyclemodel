/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 */
    .section .text.vec
    j    _start                 /* PicoRV32 resets to 0x80000000 */

    .section .text.start
    .globl _start
_start:
    la   sp, _stack_top
    call main
    li   t0, 0x800FFFF0     /* end-of-run marker: plugin stops driving virtual time */
    li   t1, -1
    sw   t1, 0(t0)
    li   t0, 0x100000       /* sifive_test finisher (QEMU virt), watched by the RTL harness */
    li   t1, 0x5555
    sw   t1, 0(t0)
1:  j    1b
