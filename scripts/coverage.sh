#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Coverage report: executed instructions per rule, and mnemonics using the default cost.
# usage: coverage.sh [model.toml]
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
export MODEL=${1:-$ROOT/models/picorv32.toml}
bash "$ROOT/scripts/run_qemu.sh" report=on | grep -E '^(CYCLES|RULE|UNMATCHED)'
