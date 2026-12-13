#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Sweep memory wait-state configurations (fetch data).
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
for cfg in "0 0" "1 0" "0 1" "2 3" "4 4"; do
    set -- $cfg
    bash "$ROOT/scripts/validate.sh" "$1" "$2"
done
