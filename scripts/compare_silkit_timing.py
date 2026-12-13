#!/usr/bin/env python3
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
"""Compare the per-transaction timing charged by the QEMU cyclemodel plugin
with the delay annotated by the SystemC model.

The SystemC bridge writes one JSON object per transaction (silkit_sc.jsonl).
Each record carries the plugin's cost_cycles/hz and the model's delay_ns, so a
single file is enough. Pass --plugin to also check that no forwarded QEMU
transaction was lost on the way to SystemC.
"""

import argparse
import json
import sys
from pathlib import Path

SILKIT_TX_END = 0x2


def load_jsonl(path):
    records = []
    for lineno, line in enumerate(path.read_text().splitlines(), 1):
        line = line.strip()
        if not line:
            continue
        try:
            records.append(json.loads(line))
        except json.JSONDecodeError as exc:
            sys.exit(f"{path}:{lineno}: invalid JSON: {exc}")
    return records


def fmt_ns(value):
    return f"{value:.1f}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sc_log", type=Path, help="SystemC bridge JSONL log")
    parser.add_argument("--plugin", type=Path, help="QEMU plugin JSONL log (silkit-log=)")
    parser.add_argument("--show", type=int, default=12, help="rows to print (default 12)")
    parser.add_argument("--tolerance-ns", type=float, default=1.0,
                        help="absolute error treated as equal (default 1 ns)")
    args = parser.parse_args()

    sc_records = load_jsonl(args.sc_log)
    if not sc_records:
        sys.exit(f"{args.sc_log}: no transactions")

    rows = []
    for rec in sc_records:
        hz = float(rec.get("hz") or 0)
        cost_cycles = float(rec.get("cost_cycles") or 0)
        cost_ns = cost_cycles * 1e9 / hz if hz else 0.0
        delay_ns = float(rec.get("delay_ns") or 0)
        err = cost_ns - delay_ns
        rows.append((rec, cost_ns, delay_ns, err))

    exact = sum(1 for _, c, d, e in rows if abs(e) <= args.tolerance_ns)
    total_cost = sum(c for _, c, _, _ in rows)
    total_delay = sum(d for _, _, d, _ in rows)
    max_abs = max(abs(e) for _, _, _, e in rows)

    print(f"transactions:      {len(rows)}")
    print(f"plugin cost total: {fmt_ns(total_cost)} ns")
    print(f"model delay total: {fmt_ns(total_delay)} ns")
    print(f"difference:        {fmt_ns(total_cost - total_delay)} ns")
    print(f"max |error|:       {fmt_ns(max_abs)} ns")
    print(f"within {args.tolerance_ns:g} ns: {exact}/{len(rows)}")

    if args.show > 0:
        print()
        print(f"{'seq':>6} {'addr':>10} {'size':>4} {'w':>1} "
              f"{'plugin_ns':>12} {'model_ns':>12} {'error_ns':>12}")
        for rec, cost_ns, delay_ns, err in rows[: args.show]:
            print(f"{rec.get('seq', -1):>6} "
                  f"0x{int(rec.get('addr', 0)):08x} "
                  f"{int(rec.get('size', 0)):>4} "
                  f"{'w' if rec.get('write') else 'r':>1} "
                  f"{cost_ns:>12.1f} {delay_ns:>12.1f} {err:>+12.1f}")

    if args.plugin:
        plugin_records = [
            r for r in load_jsonl(args.plugin)
            if not (int(r.get("flags", 0)) & SILKIT_TX_END)
        ]
        plugin_seqs = {int(r["seq"]) for r in plugin_records if "seq" in r}
        sc_seqs = {int(r["seq"]) for r in sc_records if "seq" in r}
        missing = sorted(plugin_seqs - sc_seqs)
        extra = sorted(sc_seqs - plugin_seqs)
        print()
        print(f"forwarded by QEMU: {len(plugin_seqs)}")
        print(f"seen by SystemC:   {len(sc_seqs)}")
        print(f"missing in SystemC: {len(missing)}"
              + (f" (seq {missing[:10]}{'...' if len(missing) > 10 else ''})" if missing else ""))
        print(f"not sent by QEMU:   {len(extra)}"
              + (f" (seq {extra[:10]}{'...' if len(extra) > 10 else ''})" if extra else ""))

    return 0


if __name__ == "__main__":
    sys.exit(main())