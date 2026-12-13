#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Run the test firmware on QEMU with the cyclemodel plugin.
# usage: [MODEL=models/x.toml] run_qemu.sh [plugin args...]
#   e.g. run_qemu.sh wait=0x80000000:0x100000:2:2
set -e
export LD_LIBRARY_PATH="$HOME/local/lib:$LD_LIBRARY_PATH"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MODEL=${MODEL:-$ROOT/models/picorv32.toml}
TM=/tmp/$(basename "${MODEL%.toml}").tm
python3 "$ROOT/scripts/tmc.py" "$MODEL" -o "$TM" 2>/dev/null
ARGS="model=$TM,marker=0x800FFFF0"
for a in "$@"; do ARGS="$ARGS,$a"; done
timeout -s KILL 60 "$ROOT/build-qemu/qemu-system-riscv32" -M virt -bios none -nographic -m 16M \
    -cpu rv32 -kernel "$ROOT/fw/bench.elf" -monitor none -serial none \
    -plugin "$ROOT/plugin/libcyclemodel.so,$ARGS" -d plugin -D /dev/stdout \
    | grep -E '^(MARK|CYCLES|RULE|UNMATCHED)'
