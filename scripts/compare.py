#!/usr/bin/env python3
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
"""Compare per-interval cycle counts between the QEMU plugin and the RTL run.

usage: compare.py qemu.txt rtl.txt
Each file holds lines "MARK <id> <cycle>" (interval k = MARK k+1 - MARK k).
"""
import sys


def marks(path):
    out = {}
    for line in open(path):
        p = line.split()
        if len(p) == 3 and p[0] == "MARK":
            out[int(p[1])] = int(p[2])
    return out


q, r = marks(sys.argv[1]), marks(sys.argv[2])
ids = sorted(set(q) & set(r))
names = ["alu", "shift", "mem", "branch", "muldiv", "call", "crc", "sort", "fib", "matmul"]
print(f"{'test':8} {'rtl':>8} {'qemu':>8} {'diff':>6} {'err%':>7}")
tot_q = tot_r = 0
worst = 0.0
for a, b in zip(ids, ids[1:]):
    if b >= 0xFFFFFF00:  # end-of-run marker, not a measurement point
        continue
    rc, qc = r[b] - r[a], q[b] - q[a]
    err = 100.0 * (qc - rc) / rc
    worst = max(worst, abs(err))
    tot_q += qc
    tot_r += rc
    print(f"{names[a] if a < len(names) else a:8} {rc:8d} {qc:8d} {qc - rc:6d} {err:7.3f}")
print(f"{'total':8} {tot_r:8d} {tot_q:8d} {tot_q - tot_r:6d} {100.0 * (tot_q - tot_r) / tot_r:7.3f}")
print(f"worst per-test |error| = {worst:.3f} %")
