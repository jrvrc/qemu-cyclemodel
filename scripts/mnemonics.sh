#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# List the mnemonics QEMU's disassembler produces for the test firmware.
export LD_LIBRARY_PATH="$HOME/local/lib:$LD_LIBRARY_PATH"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
timeout -s KILL 10 "$ROOT/build-qemu/qemu-system-riscv32" -M virt -bios none -nographic -m 16M \
    -cpu rv32 -kernel "$ROOT/fw/bench.elf" -monitor none -serial none -d in_asm -D /tmp/asm.log > /dev/null 2>&1
python3 - <<'EOF'
import re, collections
c = collections.Counter()
ex = {}
for line in open('/tmp/asm.log'):
    m = re.match(r'\s*0x[0-9a-f]+:\s+[0-9a-f]+\s+(\S+)\s*(.*)', line)
    if m:
        c[m.group(1)] += 1
        ex.setdefault(m.group(1), m.group(2))
for k, v in sorted(c.items()):
    print(f'{k:10} {v:5}  e.g. {ex[k]}')
EOF
