#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
#
# End-to-end demo: stock QEMU + cyclemodel plugin -> SIL Kit -> SystemC TLM
# model, then compare the plugin's per-access cycle charge with the model's
# annotated delay.
#
# Prerequisites (not installed by this script):
#   * SIL Kit (registry + headers/library), pointed to by SILKIT_ROOT
#   * SystemC, discoverable by CMake
#   * a plugin built with SIL Kit:  SILKIT_ROOT=... bash scripts/build_plugin.sh
#   * the SystemC demo built:
#       cmake -S silkit -B silkit/build && cmake --build silkit/build
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

MODEL="${MODEL:-models/picorv32.toml}"
HZ="${HZ:-100m}"
BASE="${BASE:-0x80100000}"
SIZE="${SIZE:-64}"
WAIT_CYCLES="${WAIT_CYCLES:-1}"
LATENCY_NS="${LATENCY_NS:-10}"
TOPIC="${TOPIC:-cyclemodel}"
URI="${SILKIT_URI:-silkit://localhost:8501}"
RUN_DIR="${RUN_DIR:-$ROOT/silkit/run}"
SC_DEMO="${SC_DEMO:-$ROOT/silkit/build/cyclemodel_sc_demo}"
REGISTRY="${SILKIT_REGISTRY:-$(command -v sil-kit-registry || true)}"
QEMU="${QEMU:-$ROOT/build-qemu/qemu-system-riscv32}"
PLUGIN="${PLUGIN:-$ROOT/plugin/libcyclemodel.so}"

mkdir -p "$RUN_DIR"
TM="$RUN_DIR/model.tm"
FW="$ROOT/fw/silkit_demo.elf"
PLUGIN_LOG="$RUN_DIR/qemu.jsonl"
SC_LOG="$RUN_DIR/systemc.jsonl"
QEMU_LOG="$RUN_DIR/qemu.log"

die() { echo "run_demo: $*" >&2; exit 1; }

[[ -x "$QEMU" ]] || die "QEMU not found at $QEMU (run scripts/setup.sh qemu)"
[[ -f "$PLUGIN" ]] || die "plugin not found at $PLUGIN (run scripts/build_plugin.sh)"
[[ -n "$REGISTRY" && -x "$REGISTRY" ]] || die "sil-kit-registry not found (set SILKIT_REGISTRY)"
[[ -x "$SC_DEMO" ]] || die "SystemC demo not built at $SC_DEMO (see header)"

LIBS="$HOME/local/lib"
if [[ -n "${SILKIT_ROOT:-}" ]]; then
    LIBS="$LIBS:$SILKIT_ROOT/lib:$SILKIT_ROOT/lib64"
fi
if [[ -n "${LD_LIBRARY_PATH:-}" ]]; then
    LIBS="$LIBS:$LD_LIBRARY_PATH"
fi
export LD_LIBRARY_PATH="$LIBS"

python3 scripts/tmc.py "$MODEL" -o "$TM"
make -C fw silkit_demo.elf > /dev/null

"$REGISTRY" --listen-uri "$URI" > "$RUN_DIR/registry.log" 2>&1 &
REGISTRY_PID=$!
SC_PID=""
cleanup() {
    [[ -n "$SC_PID" ]] && kill "$SC_PID" 2> /dev/null || true
    kill "$REGISTRY_PID" 2> /dev/null || true
}
trap cleanup EXIT

sleep 0.5
timeout 60s "$SC_DEMO" --participant systemc --uri "$URI" --topic "$TOPIC" \
    --log "$SC_LOG" --base "$BASE" --size "$SIZE" --latency-ns "$LATENCY_NS" \
    > "$RUN_DIR/systemc.log" 2>&1 &
SC_PID=$!
sleep 0.5

echo "QEMU -> SIL Kit -> SystemC (base=$BASE size=$SIZE wait=$WAIT_CYCLES cyc, model=${LATENCY_NS} ns)"
"$QEMU" -M virt -bios none -nographic -m 16M -cpu rv32 \
    -kernel "$FW" -monitor none -serial none \
    -plugin "$PLUGIN",model="$TM",hz="$HZ",marker=0x800FFFF0,io="$BASE:$SIZE",\
silkit=cyclemodel,silkit-uri="$URI",silkit-topic="$TOPIC",silkit-log="$PLUGIN_LOG",\
wait="$BASE:$SIZE:0:$WAIT_CYCLES" \
    -d plugin -D "$QEMU_LOG"

wait "$SC_PID" 2> /dev/null || true
SC_PID=""

echo
python3 scripts/compare_silkit_timing.py "$SC_LOG" --plugin "$PLUGIN_LOG"