#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Does QEMU exit cleanly at different simulated clock rates?
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
for hz in 100m 1m 100k; do
    echo "HZ=$hz"
    bash "$ROOT/scripts/timetest_raw.sh" $hz 1000 2>&1 | grep -E 'exit=|CYCLES'
done
