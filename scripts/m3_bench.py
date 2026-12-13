#!/usr/bin/env python3
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
"""Run the benchmark workloads on the Cortex-M3 model and print the documented
cycle bounds (bound=min and bound=max) per workload, plus a coverage report.

usage: m3_bench.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NAMES = ["alu", "shift", "mem", "branch", "muldiv", "call", "crc", "sort", "fib", "matmul"]


def run(bound, extra=()):
    env = dict(os.environ)
    if not env.get("MODEL"):
        sys.exit("set MODEL=<model.toml>")
    out = subprocess.run(
        ["bash", os.path.join(ROOT, "scripts", "m3.sh"), os.path.join(ROOT, "fw_m3", "bench_m3.elf"), f"bound={bound}", *extra],
        capture_output=True, text=True, env=env, timeout=300,
    ).stdout
    marks, rules, unmatched, total = {}, {}, [], None
    for line in out.splitlines():
        p = line.split()
        if p and p[0] == "MARK" and len(p) == 3:
            marks[int(p[1])] = int(p[2])
        elif p and p[0] == "RULE":
            rules[p[1]] = int(p[2])
        elif p and p[0] == "UNMATCHED":
            unmatched.append(p[1])
        elif p and p[0] == "CYCLES":
            total = line
    if not marks:
        sys.exit("no marker output:\n" + out)
    return marks, rules, unmatched, total


def main():
    lo, rules, unmatched, _ = run("min", ("report=on",))
    hi, _, _, _ = run("max")
    print(f"{'workload':10} {'min cycles':>11} {'max cycles':>11} {'max/min':>8}")
    tl = th = 0
    for k, name in enumerate(NAMES):
        a, b = lo[k + 1] - lo[k], hi[k + 1] - hi[k]
        tl += a
        th += b
        print(f"{name:10} {a:11d} {b:11d} {b / a:8.3f}")
    print(f"{'total':10} {tl:11d} {th:11d} {th / tl:8.3f}")
    print()
    total = sum(rules.values())
    print("instructions executed per rule (whole run, incl. start-up):")
    for name, n in sorted(rules.items(), key=lambda kv: -kv[1]):
        print(f"  {name:28} {n:8d}  {100.0 * n / total:5.1f} %")
    print("mnemonics that used the default cost (1 cycle):", " ".join(sorted(set(unmatched))))


if __name__ == "__main__":
    main()
