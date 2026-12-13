#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Print how every translated instruction was classified.
# usage: trace.sh [model.toml] [mnemonic-regex]
export LD_LIBRARY_PATH="$HOME/local/lib:$LD_LIBRARY_PATH"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MODEL=${1:-$ROOT/models/picorv32.toml}
TM=/tmp/trace_model.tm
python3 "$ROOT/scripts/tmc.py" "$MODEL" -o "$TM" 2>/dev/null
timeout -s KILL 20 "$ROOT/build-qemu/qemu-system-riscv32" -M virt -bios none -nographic -m 16M \
    -cpu rv32 -kernel "$ROOT/fw/bench.elf" -monitor none -serial none \
    -plugin "$ROOT/plugin/libcyclemodel.so,model=$TM,trace=on" 2>&1 >/dev/null | grep '^TRANS' | grep -E "${2:-.}"
