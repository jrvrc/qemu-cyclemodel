/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * Cortex-M3 timing tests taken from the Technical Reference Manual (DDI0337H,
 * section 3.3 "Instruction set summary", Table 3-1 and "Load/store timings").
 * Each test is bracketed by two marker stores; the interval between the markers
 * is the test sequence plus the "movs r6,#id" and "str r6,[r7]" of the closing
 * marker (2 cycles: ALU 1, STR with immediate offset 1).
 *
 * Test t uses markers 2*t and 2*t+1. Expected values: scripts/m3_trm_check.py.
 */
    .syntax unified
    .cpu cortex-m3
    .thumb

    .macro SETUP
    ldr  r1, =0x20002000
    str  r1, [r1]               @ self-pointer for the dependent-load test
    movs r2, #0
    ldr  r3, =0x20003000
    movs r4, #0
    movs r5, #0
    ldr  r8, =0x20004000
    .endm

    .macro MARK id
    movs r6, #\id
    str  r6, [r7]
    .endm

    .text
    .thumb_func
    .global main
main:
    ldr  r7, =0x2000FFF0

    @ 0 alu4: four 1-cycle ALU instructions
    SETUP
    MARK 0
    adds r0, r0, #1
    adds r0, r0, #1
    adds r0, r0, #1
    adds r0, r0, #1
    MARK 1

    @ 1 ldr_single: LDR is 2 cycles
    SETUP
    MARK 2
    ldr  r0, [r1]
    MARK 3

    @ 2 ldr_ldr: TRM 3.3.2 worked example, two independent loads (3 cycles in total)
    SETUP
    MARK 4
    ldr  r0, [r1]
    ldr  r1, [r2]
    MARK 5

    @ 3 ldr_str_imm: TRM 3.3.2 worked example, load then store, immediate offset (3 cycles)
    SETUP
    MARK 6
    ldr  r0, [r1, r2]
    str  r0, [r3, #20]
    MARK 7

    @ 4 ldr_str_reg: TRM 3.3.2 worked example, load then store, register offset (3 cycles)
    SETUP
    MARK 8
    ldr  r0, [r1, r2]
    str  r1, [r3, r2]
    MARK 9

    @ 5 ldr3: TRM 3.3.2 worked example, three pipelined loads (4 cycles in total)
    SETUP
    MARK 10
    ldr  r0, [r1, r5]
    ldr  r1, [r2]
    ldr  r2, [r3, #4]
    MARK 11

    @ 6 ldr_dep: second load uses the first load's destination as address (cannot pipeline)
    SETUP
    MARK 12
    ldr  r0, [r1]
    ldr  r2, [r0]
    MARK 13

    @ 7 stm8: TRM 3.3.2: an eight-register store takes 9 cycles when not stalled
    SETUP
    MARK 14
    stmia.w r8, {r0-r7}
    MARK 15

    @ 8 ldm3: Table 3-1: LDM = 1 + N (4); the 3.3.2 text gives 2+1+1 for three registers but states 5
    SETUP
    MARK 16
    ldmia.w r8, {r1, r2, r3}
    MARK 17

    @ 9 push4 / 10 pop4: PUSH, POP = 1 + N
    SETUP
    MARK 18
    push {r4-r7}
    MARK 19
    SETUP
    MARK 20
    pop  {r4-r7}
    MARK 21

    @ 11 mul / 12 mla / 13 udiv / 14 umull
    SETUP
    MARK 22
    muls r0, r1, r0
    MARK 23
    SETUP
    MARK 24
    mla  r0, r1, r2, r3
    MARK 25
    SETUP
    MARK 26
    udiv r0, r1, r3
    MARK 27
    SETUP
    MARK 28
    umull r0, r4, r1, r3
    MARK 29

    @ 15 b_taken: B = 1 + P
    SETUP
    MARK 30
    b    1f
    nop
1:
    MARK 31

    @ 16 bne_not_taken: cmp (1) + conditional branch not taken (1) + the skipped nop executes (1)
    SETUP
    MARK 32
    cmp  r0, r0
    bne  2f
    nop
2:
    MARK 33

    @ 17 beq_taken: cmp (1) + conditional branch taken (1 + P)
    SETUP
    MARK 34
    cmp  r0, r0
    beq  3f
    nop
3:
    MARK 35

    @ 18 alu_then_ldr: an ALU instruction before a load does not pipeline it
    SETUP
    MARK 36
    adds r0, r0, #1
    ldr  r0, [r1]
    MARK 37

    @ 19 str_imm: TRM 3.3.2: immediate-offset STR is one cycle
    SETUP
    MARK 38
    str  r0, [r1, #4]
    MARK 39

    @ 20 str_reg: Table 3-1 lists STR as 2 cycles (pipelinable after a load)
    SETUP
    MARK 40
    str  r0, [r1, r2]
    MARK 41

    @ 21 empty: no instructions between the markers, measures the closing marker itself
    SETUP
    MARK 42
    MARK 43

    bx   lr
    .ltorg
