/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>

#define MARKER ((volatile uint32_t *)0x800FFFF0u)
#define MTIME_LO ((volatile uint32_t *)0x0200BFF8u)  /* QEMU virt CLINT, 10 MHz */

static volatile uint32_t sink;

int main(void)
{
    for (int k = 0; k < 4; k++) {
        *MARKER = 1000 + k;               /* cycle stamp at start */
        uint32_t t0 = *MTIME_LO;
        uint32_t a = 1;
        for (int i = 0; i < 2000; i++) {
            a = a * 3 + 1;
            a ^= a >> 3;
        }
        sink = a;
        uint32_t t1 = *MTIME_LO;
        *MARKER = t1 - t0;                /* guest-visible ticks (100 ns each) */
    }
    return 0;
}
