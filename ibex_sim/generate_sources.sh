#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Resolve Ibex's RTL file list with FuseSoC (needs ibex/ and venv/, see scripts/setup.sh)
# and copy the generated Verilator inputs next to the harness:
#   ibex_sim/src/                                   RTL sources of Ibex and its primitives
#   ibex_sim/lowrisc_ibex_ibex_simple_system_0.vc   file list read by build_ibex.sh
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$HERE/.."
BUILD="$(mktemp -d)"
trap 'rm -rf "$BUILD"' EXIT

( cd "$ROOT/ibex" && "$ROOT/venv/bin/fusesoc" --cores-root=. run --target=sim --setup \
      --build-root="$BUILD" lowrisc:ibex:ibex_simple_system > "$BUILD/fusesoc.log" 2>&1 ) \
    || { tail -20 "$BUILD/fusesoc.log"; exit 1; }

SRC="$(ls -d "$BUILD"/*/sim-verilator)"
rm -rf "$HERE/src"
cp -r "$SRC/src" "$HERE/src"
cp "$SRC"/*.vc "$HERE/"
echo "generated $(find "$HERE/src" -name '*.sv' | wc -l) SystemVerilog files in $HERE/src"
