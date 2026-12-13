#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Feedback for the datasheet2timing agent: validate a draft timing description.
#   usage: agent_check.sh <model.toml> [datasheet.txt]
# Does three things and prints a short report:
#   1. schema validation / compilation (scripts/tmc.py)
#   2. provenance: every quotation in a source must occur in the datasheet text
#   3. coverage on two Cortex-M3 firmware images: executed instructions per rule,
#      and the mnemonics that fall through to the default cost
# It does not know the correct answer; it only shows what the draft covers.
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
export LD_LIBRARY_PATH="$HOME/local/lib:$LD_LIBRARY_PATH"
MODEL=${1:?usage: agent_check.sh <model.toml> [datasheet.txt]}
DS=${2:-$ROOT/datasheets/DDI0337H_section_3_3.txt}
TM=/tmp/agent_check_model.tm

echo "== 1. schema"
python3 "$ROOT/scripts/tmc.py" "$MODEL" -o "$TM" || { echo "SCHEMA ERROR"; exit 1; }

echo "== 2. provenance of quotations"
python3 "$ROOT/scripts/check_sources.py" "$MODEL" "$DS"

for ELF in trm_tests bench_m3; do
    echo "== 3. coverage on fw_m3/$ELF.elf (bound=min)"
    MODEL="$MODEL" bash "$ROOT/scripts/m3.sh" "$ROOT/fw_m3/$ELF.elf" bound=min report=on \
        | grep -E '^(CYCLES|RULE|UNMATCHED)|plugin|cyclemodel' \
        | awk '/^RULE/ {if ($3 > 0) hit = hit "  " $2 "=" $3 "\n"; else zero = zero " " $2; next}
               /^UNMATCHED/ {un = un " " $2; next}
               {print}
               END {print "rules executed:"; printf "%s", hit; print "rules never executed:" zero; print "default-cost mnemonics:" un}'
done
