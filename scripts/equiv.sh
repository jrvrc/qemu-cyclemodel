#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# The encoding-based and the mnemonic-based description of PicoRV32 must give
# identical cycle counts on the test firmware.
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
for m in picorv32 picorv32_mn; do
    MODEL="$ROOT/models/$m.toml" bash "$ROOT/scripts/run_qemu.sh" wait=0x80000000:0x100000:0:0 > /tmp/$m.txt
    echo "$m: $(grep CYCLES /tmp/$m.txt)"
done
if diff <(grep MARK /tmp/picorv32.txt) <(grep MARK /tmp/picorv32_mn.txt) > /dev/null; then
    echo "IDENTICAL marker cycle counts"
else
    echo "DIFFERENT:"
    diff <(grep MARK /tmp/picorv32.txt) <(grep MARK /tmp/picorv32_mn.txt) | head -20
fi
