#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Run Cortex-M3 firmware on QEMU mps2-an385 with the cyclemodel plugin.
# usage: m3.sh <elf> [bound=min|mid|max] [extra plugin args...]
#   env: MODEL (default models/cortex_m3.toml), TRACE=1 prints the classification trace
set -e
export LD_LIBRARY_PATH="$HOME/local/lib:$LD_LIBRARY_PATH"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ELF=${1:?elf}
BOUND=${2:-bound=min}
shift 2 || true
MODEL=${MODEL:?set MODEL=<model.toml>}
TM=/tmp/$(basename "${MODEL%.toml}").tm
python3 "$ROOT/scripts/tmc.py" "$MODEL" -o "$TM" 2>/dev/null
ARGS="model=$TM,marker=0x2000FFF0,$BOUND"
for a in "$@"; do ARGS="$ARGS,$a"; done
[ -n "$TRACE" ] && ARGS="$ARGS,trace=on"
timeout -s KILL 60 "$ROOT/build-qemu/qemu-system-arm" -M mps2-an385 -cpu cortex-m3 -nographic \
    -kernel "$ELF" -monitor none -serial none -semihosting-config enable=on,target=native \
    -plugin "$ROOT/plugin/libcyclemodel.so,$ARGS" -d plugin -D /tmp/m3_plugin.log 2> /tmp/m3_stderr.log || true
if [ -n "$TRACE" ]; then grep '^TRANS' /tmp/m3_stderr.log; fi
grep -E '^(MARK|CYCLES|RULE|UNMATCHED)' /tmp/m3_plugin.log || { echo "no plugin output"; cat /tmp/m3_stderr.log | head -5; }
