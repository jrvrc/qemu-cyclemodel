# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
PICORV32 ?= ../picorv32/picorv32.v

# Configuration matched to the cost table: RV32IM, dual-port regfile,
# serial multiplier (MUL 40 / MULH 72 cycles) and divider (40 cycles),
# two-stage shifter, no compressed ISA, no IRQ.
PARAMS = -GENABLE_MUL=1 -GENABLE_DIV=1 -GENABLE_COUNTERS=1 \
         -GPROGADDR_RESET=2147483648 -GCOMPRESSED_ISA=0 -GBARREL_SHIFTER=0 \
         -GENABLE_REGS_DUALPORT=1 -GTWO_STAGE_SHIFT=1

tb: tb.cpp $(PICORV32)
	verilator --cc --exe --build -O3 -Wno-fatal -Wno-lint -Wno-style \
	  --top-module picorv32 $(PARAMS) -Mdir obj_dir \
	  -CFLAGS "-O2" $(PICORV32) tb.cpp -o ../tb_picorv32
	@ls -la tb_picorv32

clean:
	rm -rf obj_dir tb_picorv32
