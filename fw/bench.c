/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>

#ifndef MARKER_ADDR
#define MARKER_ADDR 0x800FFFF0u
#endif
#define MARKER ((volatile uint32_t *)MARKER_ADDR)
#define MARK(i) (*MARKER = (i))

static volatile uint32_t sink;
static uint32_t buf_a[256], buf_b[256];

static uint32_t lcg(uint32_t x) { return x * 1664525u + 1013904223u; }

/* 1: register-register and register-immediate ALU instructions */
static void t_alu(void)
{
    uint32_t a = 1, b = 2, c = 3;
    for (int i = 0; i < 200; i++) {
        a = a + b; b = b ^ a; c = c | b; a = a & ~c;
        a += 7; b ^= 0x55; c |= 3;
    }
    sink = a + b + c;
}

/* 2: shifts, immediate and register amounts */
static void t_shift(void)
{
    uint32_t x = 0x12345678;
    for (int i = 0; i < 64; i++) {
        uint32_t n = (uint32_t)i;
        x = (x << 1) ^ (x >> 3);
        x ^= x << (n & 31);
        x ^= (uint32_t)((int32_t)x >> (n & 15));
    }
    sink = x;
}

/* 3: loads and stores */
static void t_mem(void)
{
    for (int i = 0; i < 256; i++) buf_a[i] = (uint32_t)i * 3;
    for (int i = 0; i < 256; i++) buf_b[i] = buf_a[i] + 1;
    sink = buf_b[100];
}

/* 4: taken and not-taken conditional branches */
static void t_branch(void)
{
    uint32_t s = 12345, cnt = 0;
    for (int i = 0; i < 300; i++) {
        s = lcg(s);
        if (s & 0x10000) cnt++;
        if ((s >> 20) & 1) cnt += 2;
    }
    sink = cnt;
}

/* 5: multiply and divide */
static void t_muldiv(void)
{
    uint32_t a = 1000003, acc = 1;
    for (int i = 1; i < 40; i++) {
        acc = acc * a + (uint32_t)i;
        acc ^= acc / (uint32_t)(i + 3);
        acc += acc % 97u;
    }
    sink = acc;
}

/* 6: indirect calls (jalr) */
static uint32_t f0(uint32_t x) { return x + 1; }
static uint32_t f1(uint32_t x) { return x ^ 0xaa; }
static uint32_t (*volatile fn[2])(uint32_t) = { f0, f1 };
static void t_call(void)
{
    uint32_t x = 0;
    for (int i = 0; i < 100; i++) x = fn[i & 1](x);
    sink = x;
}

/* 7: bitwise CRC32 over 128 bytes */
static void t_crc(void)
{
    uint32_t crc = 0xffffffffu;
    const uint8_t *p = (const uint8_t *)buf_a;
    for (int i = 0; i < 128; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    sink = crc;
}

/* 8: insertion sort of 48 words */
static void t_sort(void)
{
    uint32_t s = 99;
    for (int i = 0; i < 48; i++) { s = lcg(s); buf_b[i] = s >> 8; }
    for (int i = 1; i < 48; i++) {
        uint32_t v = buf_b[i];
        int j = i - 1;
        while (j >= 0 && buf_b[j] > v) { buf_b[j + 1] = buf_b[j]; j--; }
        buf_b[j + 1] = v;
    }
    sink = buf_b[0] + buf_b[47];
}

/* 9: recursive Fibonacci */
static uint32_t fib(uint32_t n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static void t_fib(void) { sink = fib(12); }

/* 10: 8x8 integer matrix product */
static void t_matmul(void)
{
    static uint32_t A[64], B[64], C[64];
    for (int i = 0; i < 64; i++) { A[i] = (uint32_t)i + 1; B[i] = (uint32_t)(64 - i); }
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 8; j++) {
            uint32_t s = 0;
            for (int k = 0; k < 8; k++) s += A[i * 8 + k] * B[k * 8 + j];
            C[i * 8 + j] = s;
        }
    sink = C[0] + C[63];
}

static void (*const tests[])(void) = {
    t_alu, t_shift, t_mem, t_branch, t_muldiv, t_call, t_crc, t_sort, t_fib, t_matmul,
};

int main(void)
{
    MARK(0);
    for (uint32_t i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        tests[i]();
        MARK(i + 1);
    }
    return 0;
}
