#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Run QEMU+plugin and an RTL core with the same wait-state configuration and compare.
# usage: [CORE=picorv32|ibex] validate.sh [fetch_ws data_ws]
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CORE=${CORE:-picorv32}
case "$CORE" in
    picorv32) export MODEL="$ROOT/models/picorv32.toml"; RTL="$ROOT/rtl/tb_picorv32" ;;
    ibex)     export MODEL="$ROOT/models/ibex_small.toml"; RTL="$ROOT/ibex_sim/tb_ibex_m2_b0_w0" ;;
    *) echo "unknown CORE $CORE"; exit 2 ;;
esac
F=${1:-0}
D=${2:-0}
REGION=0x80000000:0x100000:$F:$D
bash "$ROOT/scripts/run_qemu.sh" wait=$REGION > /tmp/qemu_$CORE.txt
"$RTL" --marker 0x800FFFF0 --wait $REGION "$ROOT/fw/bench.bin" > /tmp/rtl_$CORE.txt
echo "== $CORE, wait states: fetch=$F data=$D"
python3 "$ROOT/scripts/compare.py" /tmp/qemu_$CORE.txt /tmp/rtl_$CORE.txt
