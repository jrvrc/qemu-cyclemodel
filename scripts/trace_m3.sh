#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Print how each translated Cortex-M3 instruction was classified.
# usage: trace_m3.sh [elf] [grep-pattern]
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
export LD_LIBRARY_PATH="$HOME/local/lib:$LD_LIBRARY_PATH"
ELF=${1:-$ROOT/fw_m3/trm_tests.elf}
TRACE=1 bash "$ROOT/scripts/m3.sh" "$ELF" bound=min 2>&1 | grep -E "${2:-TRANS}" | sed 's/ n=-\?[0-9]*//'
