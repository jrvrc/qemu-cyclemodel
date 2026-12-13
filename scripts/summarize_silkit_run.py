#!/usr/bin/env python3
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
"""Summarize and compare two SIL Kit runs (flat timing versus a datasheet model).

Each run directory is produced by silkit/run_demo.sh and contains qemu.log and
systemc.jsonl. The flat run is the icount-like baseline (one cycle per
instruction, no memory wait states); the datasheet run is the PicoRV32 model.
"""

import argparse
import json
import re
import sys
from pathlib import Path

CYCLES_RE = re.compile(r"CYCLES total=(\d+) insns=(\d+) time_ns=(\d+)")
MARK_RE = re.compile(r"MARK (\d+) (\d+)")


def load_run(path):
    qemu_log = (path / "qemu.log").read_text()
    match = CYCLES_RE.search(qemu_log)
    if not match:
        sys.exit(f"{path}/qemu.log: no CYCLES line")
    cycles, insns, time_ns = (int(v) for v in match.groups())

    marks = [(int(value), int(cycle)) for value, cycle in MARK_RE.findall(qemu_log)]
    marks = [(value, cycle) for value, cycle in marks if value != 0xFFFFFFFF]

    tx = [json.loads(line) for line in (path / "systemc.jsonl").read_text().splitlines() if line.strip()]
    if not tx:
        sys.exit(f"{path}/systemc.jsonl: no transactions")

    hz = next((float(r["hz"]) for r in tx if r.get("hz")), 0.0)
    if not hz:
        sys.exit(f"{path}/systemc.jsonl: no clock")

    def ns(cycles_):
        return cycles_ * 1e9 / hz

    cost_ns = sum(float(r.get("cost_cycles", 0)) * 1e9 / float(r["hz"]) for r in tx if r.get("hz"))
    delay_ns = sum(float(r.get("delay_ns", 0)) for r in tx)
    within = sum(
        1
        for r in tx
        if abs(float(r.get("cost_cycles", 0)) * 1e9 / float(r["hz"]) - float(r.get("delay_ns", 0))) <= 1.0
    )

    return {
        "cycles": cycles,
        "insns": insns,
        "time_ns": time_ns,
        "marks": marks,
        "tx": tx,
        "hz": hz,
        "cost_ns": cost_ns,
        "delay_ns": delay_ns,
        "within": within,
        "first_ns": float(tx[0]["qemu_ns"]),
        "last_ns": float(tx[-1]["qemu_ns"]),
        "window_ns": float(tx[-1]["qemu_ns"]) - float(tx[0]["qemu_ns"]),
        "mark_ns": {value: ns(cycle) for value, cycle in marks},
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("flat", type=Path, help="run directory for the flat model")
    parser.add_argument("datasheet", type=Path, help="run directory for the datasheet model")
    parser.add_argument("--flat-mark", type=int, default=0x103,
                        help="marker value whose time is compared (default 0x103)")
    args = parser.parse_args()

    flat = load_run(args.flat)
    data = load_run(args.datasheet)

    rows = [
        ("total guest cycles", f"{flat['cycles']}", f"{data['cycles']}"),
        ("total guest time", f"{flat['time_ns'] / 1000:.3f} us", f"{data['time_ns'] / 1000:.3f} us"),
        ("instructions executed", f"{flat['insns']}", f"{data['insns']}"),
        ("peripheral transactions", f"{len(flat['tx'])}", f"{len(data['tx'])}"),
        ("first access", f"{flat['first_ns']:.1f} ns", f"{data['first_ns']:.1f} ns"),
        ("last access", f"{flat['last_ns']:.1f} ns", f"{data['last_ns']:.1f} ns"),
        ("access window", f"{flat['window_ns']:.1f} ns", f"{data['window_ns']:.1f} ns"),
        ("plugin access charge", f"{flat['cost_ns']:.1f} ns", f"{data['cost_ns']:.1f} ns"),
        ("model annotated delay", f"{flat['delay_ns']:.1f} ns", f"{data['delay_ns']:.1f} ns"),
        ("plugin - model", f"{flat['cost_ns'] - flat['delay_ns']:+.1f} ns",
         f"{data['cost_ns'] - data['delay_ns']:+.1f} ns"),
        ("within 1 ns", f"{flat['within']}/{len(flat['tx'])}", f"{data['within']}/{len(data['tx'])}"),
    ]

    if args.flat_mark in flat["mark_ns"] and args.flat_mark in data["mark_ns"]:
        rows.append((f"time at marker 0x{args.flat_mark:x}",
                     f"{flat['mark_ns'][args.flat_mark]:.1f} ns",
                     f"{data['mark_ns'][args.flat_mark]:.1f} ns"))

    width = max(len(label) for label, _, _ in rows)
    print(f"{'metric':<{width}}  {'flat 1-cycle':>16}  {'datasheet':>16}")
    print("-" * (width + 36))
    for label, left, right in rows:
        print(f"{label:<{width}}  {left:>16}  {right:>16}")

    speedup = data["time_ns"] / flat["time_ns"] if flat["time_ns"] else 0.0
    print()
    print(f"datasheet / flat guest time: {speedup:.2f}x")
    if flat["window_ns"]:
        print(f"datasheet / flat access window: {data['window_ns'] / flat['window_ns']:.2f}x")
    return 0


if __name__ == "__main__":
    sys.exit(main())