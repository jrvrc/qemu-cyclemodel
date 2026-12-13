#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Run the (corrected) TRM check on the held-out reference and on the extracted model.
cd "$(dirname "$0")/.."
sed -i 's/\r$//' fw_m3/*.S verification/*.py
make -C fw_m3 > /dev/null 2>&1 || { echo "firmware build failed"; exit 1; }
echo "######## reference (held out)"
MODEL=verification/reference/cortex_m3.toml python3 verification/m3_trm_check.py
echo
echo "######## extracted by the agent"
MODEL=models/extracted/cortex_m3.toml python3 verification/m3_trm_check.py
