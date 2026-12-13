#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Compare the extracted model with the reference after aligning the reference to the
# extracted model's reading of the manual's STR contradiction (table: STR = 2, pairs after LDR).
cd "$(dirname "$0")/.."
python3 - <<'EOF'
import re
t = open("verification/reference/cortex_m3.toml", encoding="utf-8").read()
# store_imm: 1 -> 2 cycles
t = re.sub(r'(name = "store_imm".*?\ncycles = )1', r'\g<1>2', t, flags=re.S)
# store_imm may follow a load in a pair
t = t.replace('next = ["load", "store_reg"]', 'next = ["load", "store_reg", "store_imm"]')
open("/tmp/reference_str_table.toml", "w", encoding="utf-8").write(t)
EOF
python3 verification/compare_models.py /tmp/reference_str_table.toml models/extracted/cortex_m3.toml 2>&1 | sed -n '1,/== 3/p' | grep -v '== 3'
