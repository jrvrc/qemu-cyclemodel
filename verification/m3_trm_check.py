#!/usr/bin/env python3
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
"""Check the Cortex-M3 model against the worked examples and cycle counts of the TRM.

usage: m3_trm_check.py
Runs fw_m3/trm_tests.elf on QEMU with the cyclemodel plugin at bound=min and
bound=max and compares each test sequence with the value or range the TRM
(DDI0337H, section 3.3) states.

Test t is bracketed by markers 2t and 2t+1; the interval also contains the
closing marker's "movs r6,#id" and "str r6,[r7]". Their cost depends on how the
model reads the manual's STR statements, so it is measured with an empty test
(markers 42 and 43) and subtracted. Where the manual contradicts itself, either
documented reading is accepted (listed in the last column of TESTS).
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODEL = os.environ.get("MODEL") or os.path.join(ROOT, "verification", "reference", "cortex_m3.toml")

# (id, name, expected_min, expected_max, where the TRM says it)
TESTS = [
    (0, "alu4", 4, 4, "Table 3-1: ALU instructions 1 cycle each"),
    (1, "ldr_single", 2, 2, "Table 3-1: LDR 2"),
    (2, "ldr_ldr", 3, 3, "3.3.2 (p.37), worked example: two independent loads, 3 cycles in total"),
    (3, "ldr_str_imm", 3, 3, "3.3.2 (p.37), worked example: load then store of the loaded value, immediate offset, 3 cycles"),
    (4, "ldr_str_reg", 3, 3, "3.3.2 (p.37), worked example: load then store, register offset, 3 cycles"),
    (5, "ldr3", 4, 4, "3.3.2 (p.37), worked example: three pipelined loads, 4 cycles in total"),
    (6, "ldr_dep", 4, 4, "inferred: dependent loads cannot pipeline (2 + 2)"),
    (7, "stm8", 9, 9, "3.3.2 (p.37): an eight-register store takes 9 cycles when not stalled"),
    (8, "ldm3", 4, 4, "Table 3-1: LDM = 1 + N = 4; the 3.3.2 text (p.37) gives a three-register example whose arithmetic (2+1+1) is 4, not the 5 it states"),
    (9, "push4", 5, 5, "Table 3-1: PUSH 1 + N"),
    (10, "pop4", 5, 5, "Table 3-1: POP 1 + N"),
    (11, "mul", 1, 1, "Table 3-1: MUL 1"),
    (12, "mla", 2, 2, "Table 3-1: MLA 2"),
    (13, "udiv", 2, 12, "Table 3-1: UDIV 2 to 12"),
    (14, "umull", 3, 5, "Table 3-1: UMULL 3 to 5"),
    (15, "b_taken", 2, 4, "Table 3-1: B 1 + P, P = 1..3"),
    (16, "bne_not_taken", 3, 3, "Table 3-1: cmp 1 + not-taken B<cc> 1 + the skipped nop 1"),
    (17, "beq_taken", 3, 5, "Table 3-1: cmp 1 + taken B<cc> 1 + P"),
    (18, "alu_then_ldr", 3, 3, "3.3.2: only a following LDR/STR pipelines; ALU 1 + LDR 2"),
    (19, "str_imm", 1, 1, "3.3.2 (p.36): immediate-offset STR is one cycle (Table 3-1 says 2: either reading accepted)", (1, 2)),
    (20, "str_reg", 2, 2, "Table 3-1: STR 2", None),
]
EMPTY_TEST = 21   # markers 42 and 43 back to back: the cost of the closing marker itself


def run(bound):
    env = dict(os.environ, MODEL=MODEL)
    out = subprocess.run(
        ["bash", os.path.join(ROOT, "scripts", "m3.sh"), os.path.join(ROOT, "fw_m3", "trm_tests.elf"), f"bound={bound}"],
        capture_output=True, text=True, env=env, timeout=120,
    ).stdout
    marks = {}
    for line in out.splitlines():
        p = line.split()
        if len(p) == 3 and p[0] == "MARK":
            marks[int(p[1])] = int(p[2])
    if not marks:
        sys.exit("no marker output:\n" + out)
    return marks


def main():
    lo, hi = run("min"), run("max")
    # The closing marker (movs + str) is part of every interval; measure its cost with
    # the model under test (an empty test) instead of assuming it.
    ov_lo = lo[2 * EMPTY_TEST + 1] - lo[2 * EMPTY_TEST]
    ov_hi = hi[2 * EMPTY_TEST + 1] - hi[2 * EMPTY_TEST]
    print(f"closing-marker overhead measured with this model: {ov_lo} (min) / {ov_hi} (max) cycles")
    ok = True
    print(f"{'test':15} {'TRM':>7} {'model min':>10} {'model max':>10}  status")
    for entry in TESTS:
        tid, name, emin, emax, src = entry[:5]
        alts = entry[5] if len(entry) > 5 else None
        a, b = 2 * tid, 2 * tid + 1
        mmin = lo[b] - lo[a] - ov_lo
        mmax = hi[b] - hi[a] - ov_hi
        good = (mmin == emin and mmax == emax) or bool(alts and mmin in alts and mmax in alts)
        ok &= good
        exp = f"{emin}" if emin == emax else f"{emin}-{emax}"
        if alts:
            exp = "/".join(str(x) for x in alts)
        print(f"{name:15} {exp:>7} {mmin:10d} {mmax:10d}  {'ok' if good else 'MISMATCH'}   {src}")
    print("all TRM checks passed" if ok else "some TRM checks failed")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
