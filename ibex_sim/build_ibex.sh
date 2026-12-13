#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Build the Ibex Verilator harness (tb_ibex) from the FuseSoC-generated sources.
#   usage: build_ibex.sh [RV32M_SEL] [BranchTargetALU] [WritebackStage]
#   defaults: 2 0 0 = 'small' configuration (fast multi-cycle multiplier)
set -e
cd "$(dirname "$0")"
M=${1:-2}; B=${2:-0}; W=${3:-0}
OUT=obj_m${M}_b${B}_w${W}

# Keep include dirs, lint waivers and RTL; drop the simple-system top, its
# peripherals, the tracer and all C++ sources, and the build options.
grep -E '^(\+incdir|-CFLAGS -I|src/.*\.(sv|vlt)$)' lowrisc_ibex_ibex_simple_system_0.vc \
  | grep -v -E 'ibex_simple_system\.sv|sim_shared|ibex_top_tracing|ibex_tracer' > filtered.vc

verilator --cc --exe --build -O3 -Wno-fatal -Wno-lint -Wno-style -Wno-UNOPTFLAT \
  -f filtered.vc -DDISABLE_PRIM_CDC_RAND_DELAY \
  --top-module ibex_wrap -GRV32M_SEL=$M -GBranchTargetALU=$B -GWritebackStage=$W \
  --Mdir $OUT -CFLAGS "-std=c++17 -O2" \
  ibex_wrap.sv tb_ibex.cpp -o ../tb_ibex_m${M}_b${B}_w${W} 2>&1 | grep -v '^%Warning' | tail -25
ls -la tb_ibex_m${M}_b${B}_w${W}
