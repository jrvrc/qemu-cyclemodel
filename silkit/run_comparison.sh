#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
#
# Run the SIL Kit + SystemC demo twice with the same firmware and peripheral:
#   1. flat timing (one cycle per instruction, no memory wait states) - the
#      icount-like baseline,
#   2. the PicoRV32 datasheet timing description and one wait-state cycle per
#      peripheral access.
# Then print the timing comparison. Environment is the same as run_demo.sh.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

RUN_ROOT="${RUN_ROOT:-$ROOT/silkit/run}"
MODEL_FLAT="${MODEL_FLAT:-models/flat.toml}"
MODEL_DATASHEET="${MODEL_DATASHEET:-models/picorv32.toml}"

mkdir -p "$RUN_ROOT"

echo "== flat timing =="
MODEL="$MODEL_FLAT" WAIT_CYCLES=0 RUN_DIR="$RUN_ROOT/flat" \
    bash "$ROOT/silkit/run_demo.sh" > "$RUN_ROOT/flat.out" 2>&1
echo "  log: $RUN_ROOT/flat.out"

echo "== PicoRV32 datasheet timing =="
MODEL="$MODEL_DATASHEET" WAIT_CYCLES=1 RUN_DIR="$RUN_ROOT/picorv32" \
    bash "$ROOT/silkit/run_demo.sh" > "$RUN_ROOT/picorv32.out" 2>&1
echo "  log: $RUN_ROOT/picorv32.out"

echo
python3 "$ROOT/scripts/summarize_silkit_run.py" "$RUN_ROOT/flat" "$RUN_ROOT/picorv32"