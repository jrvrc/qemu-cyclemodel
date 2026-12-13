#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Run every check of this repository (needs scripts/setup.sh to have run).
#   1. firmware and plugin are rebuilt
#   2. QEMU time control behaves at several simulated clock rates (exit check)
#   3. PicoRV32 and Ibex: plugin versus Verilator RTL over wait-state configurations
#   4. encoding-based and mnemonic-based PicoRV32 descriptions agree
#   5. Cortex-M3: the manual's worked examples, for the hand-written reference and the
#      agent-extracted description, and their comparison
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
sed -i 's/\r$//' plugin/*.c fw/*.c fw/*.S fw/*.ld fw/Makefile fw_m3/*.S fw_m3/*.ld fw_m3/Makefile \
    models/*.toml models/extracted/*.toml scripts/*.sh scripts/*.py verification/*.sh verification/*.py 2> /dev/null || true
bash scripts/build_plugin.sh
make -C fw > /dev/null 2>&1
make -C fw_m3 > /dev/null 2>&1
python3 scripts/tmc.py models/picorv32.toml -o /tmp/picorv32.tm

echo; echo "################ time control"
bash scripts/exit_check.sh
echo; echo "################ PicoRV32 versus RTL"
CORE=picorv32 bash scripts/sweep.sh
echo; echo "################ Ibex versus RTL"
CORE=ibex bash scripts/sweep.sh
echo; echo "################ encoding versus mnemonic description"
bash scripts/equiv.sh
echo; echo "################ Cortex-M3: manual's worked examples"
bash verification/run_trm_check.sh
echo; echo "################ Cortex-M3: extracted description versus reference"
bash verification/aligned_compare.sh
if [ -f datasheets/DDI0337H_section_3_3.txt ]; then
    echo; echo "################ source references of the shipped description versus the manual text"
    python3 scripts/check_sources.py models/extracted/cortex_m3.toml datasheets/DDI0337H_section_3_3.txt
else
    echo; echo "(skipped: source reference check, datasheets/DDI0337H_section_3_3.txt not present, see datasheets/README.md)"
fi
