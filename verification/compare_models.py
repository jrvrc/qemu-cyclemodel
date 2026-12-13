#!/usr/bin/env python3
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
"""Compare an extracted timing description with the held-out reference.

usage: compare_models.py reference.toml extracted.toml

1. Per-instruction static cost (bound=min and bound=max) on both Cortex-M3
   firmware images: every translated instruction is classified by both models
   and the costs are compared.
2. Cycle totals of the benchmark workloads (bound=min and bound=max), which also
   cover taken-branch penalties and run-time costs.
3. The TRM worked-example check (verification/m3_trm_check.py) with the extracted model.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ELFS = ["trm_tests", "bench_m3"]
TRANS_RE = re.compile(r"^TRANS (0x[0-9a-f]+) (.*?)\s+rule=(\S+) cost=(\d+)( \(dynamic\))? n=(-?\d+)( \(paired\))?")


def m3(model, elf, bound, trace=False, report=False):
    env = dict(os.environ, MODEL=model)
    if trace:
        env["TRACE"] = "1"
    args = ["bash", os.path.join(ROOT, "scripts", "m3.sh"), os.path.join(ROOT, "fw_m3", elf + ".elf"), f"bound={bound}"]
    if report:
        args.append("report=on")
    return subprocess.run(args, capture_output=True, text=True, env=env, timeout=300).stdout


def classify(model, elf, bound):
    out = {}
    for line in m3(model, elf, bound, trace=True).splitlines():
        m = TRANS_RE.match(line)
        if m:
            pc, text, rule, cost, dyn, n, paired = m.groups()
            out.setdefault(pc, (text, rule, int(cost), bool(dyn), bool(paired)))
    return out


def marks(model, elf, bound):
    d = {}
    for line in m3(model, elf, bound).splitlines():
        p = line.split()
        if len(p) == 3 and p[0] == "MARK":
            d[int(p[1])] = int(p[2])
    return d


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    ref, new = sys.argv[1], sys.argv[2]

    print("== 1. per-instruction cost (static, incl. pairing)")
    for elf in ELFS:
        for bound in ("min", "max"):
            a, b = classify(ref, elf, bound), classify(new, elf, bound)
            same = sum(1 for pc in a if pc in b and a[pc][2] == b[pc][2] and a[pc][3] == b[pc][3])
            diffs = [(pc, a[pc], b.get(pc)) for pc in a if pc not in b or a[pc][2] != b[pc][2] or a[pc][3] != b[pc][3]]
            print(f"{elf} bound={bound}: {same}/{len(a)} instructions with equal cost, {len(diffs)} differ")
            shown = {}
            for pc, ra, rb in diffs:
                key = (ra[0].split()[0], ra[2], rb[2] if rb else None, ra[1], rb[1] if rb else None)
                shown.setdefault(key, []).append(pc)
            for (mn, ca, cb, rra, rrb), pcs in sorted(shown.items(), key=lambda kv: -len(kv[1]))[:12]:
                print(f"   {mn:10} reference {ca} ({rra})  extracted {cb} ({rrb})   x{len(pcs)}")

    print("\n== 2. benchmark cycle totals (10 workloads)")
    for bound in ("min", "max"):
        tot = []
        for model in (ref, new):
            mk = marks(model, "bench_m3", bound)
            tot.append(mk.get(10, 0) - mk.get(0, 0))
        diff = tot[1] - tot[0]
        print(f"bound={bound}: reference {tot[0]}, extracted {tot[1]}, difference {diff:+d} ({100.0 * diff / tot[0]:+.2f} %)")

    print("\n== 3. TRM worked-example check with the extracted model")
    r = subprocess.run([sys.executable, os.path.join(ROOT, "verification", "m3_trm_check.py")],
                       capture_output=True, text=True, env=dict(os.environ, MODEL=new), timeout=600)
    print(r.stdout.strip() or r.stderr.strip())


if __name__ == "__main__":
    main()
