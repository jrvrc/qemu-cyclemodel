#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Smoke test: the same firmware binary must run on QEMU, PicoRV32 RTL and Ibex RTL.
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
make -C "$ROOT/fw" > /dev/null 2>&1 || { echo "firmware build failed"; exit 1; }
echo "--- PicoRV32"; "$ROOT/rtl/tb_picorv32" --marker 0x800FFFF0 "$ROOT/fw/bench.bin" | tail -3
echo "--- Ibex";     "$ROOT/ibex_sim/tb_ibex_m2_b0_w0" --marker 0x800FFFF0 "$ROOT/fw/bench.bin" | tail -14
echo "--- QEMU";     bash "$ROOT/scripts/run_qemu.sh" | tail -3
