/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 *
 * Demo firmware for the SIL Kit bridge: reads and writes a synthetic
 * memory-mapped window so that the plugin forwards real bus transactions.
 * The window is inside QEMU's RAM (observe-only; QEMU does not wait for the
 * SystemC model).
 */
#include <stdint.h>

#ifndef MARKER_ADDR
#define MARKER_ADDR 0x800FFFF0u
#endif
#ifndef IO_BASE
#define IO_BASE 0x80100000u
#endif

#define MARKER ((volatile uint32_t *)MARKER_ADDR)
#define IO ((volatile uint32_t *)IO_BASE)
#define MARK(v) (*MARKER = (uint32_t)(v))

int main(void)
{
    uint32_t sum = 0;

    MARK(0x100);
    for (uint32_t i = 0; i < 16; i++) {
        IO[i] = 0xa0000000u + i;
    }
    MARK(0x101);

    for (uint32_t i = 0; i < 16; i++) {
        sum += IO[i];
    }
    MARK(0x102);

    for (uint32_t i = 0; i < 16; i++) {
        IO[i] = sum ^ i;
    }
    MARK(0x103);

    return (int)sum;
}