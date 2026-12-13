#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Bounded run of the timing firmware; prints raw plugin output.
export LD_LIBRARY_PATH="$HOME/local/lib:$LD_LIBRARY_PATH"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
HZ=${1:-100k}
QUANTUM=${2:-1000}
python3 "$ROOT/scripts/tmc.py" "$ROOT/models/picorv32.toml" -o /tmp/picorv32.tm 2>/dev/null
timeout -s KILL 20 "$ROOT/build-qemu/qemu-system-riscv32" -M virt -bios none -nographic -m 16M -cpu rv32 \
    -kernel "$ROOT/fw/timetest.elf" -monitor none -serial none \
    -plugin "$ROOT/plugin/libcyclemodel.so,model=/tmp/picorv32.tm,marker=0x800FFFF0,hz=$HZ,quantum=$QUANTUM" \
    -d plugin -D /tmp/tt.log
echo "exit=$?"
cat /tmp/tt.log | head -20
