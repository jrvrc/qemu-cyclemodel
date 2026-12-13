# Validation log of the cycle-cost QEMU plugin (PicoRV32, Ibex, Cortex-M3, datasheet2timing agent)

Date: 2026-12-12. This is the detailed log of how the repository's results were obtained; the README has the summary and the usage instructions. Paths are relative to the repository root.

## What was built

| Part | File | Purpose |
|---|---|---|
| Timing description | `models/picorv32.toml` | Per-instruction cycles quoted from the PicoRV32 README ("Cycles per Instruction Performance"); every rule has a `source` and an `assumed` flag |
| Timing description (mnemonic form) | `models/picorv32_mn.toml` | The same costs written against disassembly mnemonics, the form a datasheet converter can produce |
| Compiler | `scripts/tmc.py` | Validates a TOML description (schema, regexes, expressions, mandatory sources) and compiles it to the flat `.tm` file; prints how many rules are assumptions |
| Plugin | `plugin/cyclemodel.c` | Generic engine, no core-specific constants: loads a `.tm` file, charges each instruction its cost, adds memory wait states per address range, drives QEMU's virtual clock, optional coverage report (`report=on`) and classification trace (`trace=on`) |
| Firmware | `fw/` | Bare-metal RV32IM benchmark: 10 workloads, a marker store at `0x800FFFF0` after each one |
| RTL harness | `rtl/tb.cpp`, `rtl/Makefile` | Verilator model of PicoRV32 (RV32IM, MUL/DIV enabled) with the same memory map, marker and wait-state options |
| Scripts | `scripts/` | `setup.sh` (fetch and build everything), `run_checks.sh` (all checks), `validate.sh` (`CORE=picorv32|ibex`), `sweep.sh`, `compare.py`, `equiv.sh`, `coverage.sh`, `trace.sh`, `mnemonics.sh`, `smoke.sh` |
| Ibex timing description | `models/ibex_small.toml` | Ibex 'small' configuration, from the Ibex Reference Guide, "Pipeline Details" |
| Ibex RTL harness | `ibex_sim/` | `ibex_wrap.sv` (wrapper exposing only the memory interfaces), `tb_ibex.cpp` (memory model, marker, wait states), `build_ibex.sh`; sources resolved with FuseSoC from the Ibex repository (`ibex/`, Verilator build in `ibex_sim/obj_*`) |
| Cortex-M3 timing description | `verification/reference/cortex_m3.toml` (hand-written, held out from the agent) and `models/extracted/cortex_m3.toml` (written by the agent, see step 4) | From the Cortex-M3 TRM (DDI0337H) Table 3-1 and section 3.3.2; every rule and range parameter quotes its source (the reference's quotations are partly paraphrased, see step 4) |
| Cortex-M3 firmware | `fw_m3/` | Startup/vector table for QEMU `mps2-an385`, TRM worked-example tests (`trm_tests.S`), the same benchmark workloads (`../fw/bench.c`) |
| Cortex-M3 checks | `verification/m3_trm_check.py`, `scripts/m3_bench.py`, `scripts/m3.sh`, `scripts/trace_m3.sh` | TRM example check (the model is passed in `MODEL=`), documented cycle bounds per workload, coverage and classification trace |

Versions: QEMU 11.1.4 (`riscv32-softmmu`, `--enable-plugins`), Verilator 5.020, PicoRV32 from `YosysHQ/picorv32` (main), `riscv64-unknown-elf-gcc` 13.2.0 with `-march=rv32im -mabi=ilp32`.

## Method

- The cost table comes from the README only. The RTL was not used to fit or change it.
- Both sides run the same `fw/bench.bin` and print `MARK <id> <cycle>` when the firmware stores to the marker address.
- Comparison uses **marker-to-marker intervals**. This removes the start-up difference (QEMU's `virt` boot ROM runs about 23 cycles that the RTL harness does not).
- The plugin and the harness use identical wait-state settings: `wait=<base>:<size>:<fetch_ws>:<data_ws>`, applied to the whole RAM region, per memory transfer.

### Cost model (PicoRV32 README, zero-wait memory)

| Instruction | Cycles |
|---|---|
| jal | 3 |
| ALU reg+imm, ALU reg+reg | 3 |
| branch not taken / taken | 3 / 5 |
| load, store | 5 |
| jalr | 6 |
| shifts | 4-14 |
| MUL / MULH* / DIV, REM | 40 / 72 / 40 |

Assumptions that the README does not state (these turned out to be consistent with the RTL, see below):
- lui/auipc are charged like ALU reg+imm.
- A shift costs `4 + (shamt >> 2) + (shamt & 3)`. This is consistent with the documented 4-14 range, but the README does not give the formula.
- CSR, fence, ecall and ebreak are charged like an ALU instruction; the firmware does not use them, so this is untested.

## Generic engine and timing description (step 1 of the generic-plugin plan)

The first version had the PicoRV32 costs hard-coded in a C header. The plugin is now a generic engine and the costs live in a TOML file:

```toml
[[rule]]
name = "shift_imm"
match = [[0xfe00707f, 0x00001013], [0xfe00707f, 0x00005013], [0xfe00707f, 0x40005013]]
n = "imm:20:5"                          # operand n = instruction bits [24:20]
cycles = "4 + (n >> 2) + (n & 3)"       # integer or expression over n
source = "README CPI table: 'shift operations' = 4-14; formula inferred"
assumed = true
```

- A rule matches by encoding (`match`, mask/value pairs) and/or by disassembly mnemonic (`mnemonic`, a regex on the first token). The first matching rule wins; anything else gets `default`.
- `cycles` is an integer or an expression (`+ - * / % << >> & | ^`, parentheses, the operand `n`). `n` is an immediate or register field of the encoding (`imm:lsb:width`, `reg:lsb:width`) or the last disassembly operand (`last`, a number or a register name). Register operands are read at run time.
- `branch_taken_extra` marks a conditional branch with a taken-branch penalty; `mem = true` marks loads/stores (data wait states, marker detection).
- `tmc.py` rejects unknown keys, missing sources, bad regexes and malformed expressions.

Regression checks (all passed):

- The generic plugin reproduces every number of the hard-coded version, including the known fetch wait-state error (tables above).
- The encoding-based and the mnemonic-based descriptions give **identical marker cycle counts** (`scripts/equiv.sh`). QEMU's RISC-V disassembler prints pseudo-instructions (`mv`, `j`, `ret`, `bnez`, `neg`, ...), so a mnemonic description has to list them explicitly.
- `report=on` prints the executed instructions per rule and the mnemonics that used the default cost. For PicoRV32 the default is used by `lui`, `auipc` and (in QEMU's boot ROM only) `csrrs`, which is exactly the documented assumption that the README gives no cost for them. This is the coverage report a datasheet converter needs.

A bug found on the way: the "last operand" parser advanced its pointer twice and read only the final character of the operand. The mnemonic-based model exposed it (cycle counts differed from the encoding-based one), which is the value of keeping both forms as a cross-check.

## Step 2: a pipelined core (Ibex)

### Why Ibex and not Cortex-M3

The plan was a Cortex-M3 description from the Arm Technical Reference Manual. That is blocked for now: Arm's documentation site (developer.arm.com / support.arm.com) is a JavaScript application that returns no content to this tooling, the old static Information Center URLs redirect to it, and no readable mirror was found. There is also no reference to validate a Cortex-M3 model against (no hardware, and the Arm cycle model is licensed). Ibex tests the same question, whether the description language can express a pipelined core's documented timing, and has a readable manual and open RTL. If the TRM PDF is placed in the project folder, the Cortex-M3 step can be done later (an OCR pipeline can parse it).

### Ibex description

`models/ibex_small.toml` follows the Ibex "Pipeline Details" table (2-stage pipeline, no branch-target ALU, fast multi-cycle multiplier, memory answering in the minimum time). The manual counts stall cycles ("when an instruction stalls for X cycles X + 1 cycles pass before a new instruction enters the ID/EX stage"), so cost = 1 + stall:

| Instruction | Documented stall | Cost in the model |
|---|---:|---:|
| integer computational, CSR | 0 | 1 (default) |
| load, store | 1 - N | 2 |
| jal, jalr | 1 - N | 2 |
| branch not taken / taken | 0 / 2 - N | 1 / 3 |
| MUL / MULH (fast multi-cycle multiplier) | 2 / 3 | 3 / 4 |
| DIV, REM | 1 if divisor 0, else 37 | 2 or 38 |

The only language extension this needed was comparison operators in cost expressions (`==`, `!=`, `<`, `>`, `<=`, `>=`), for the divisor-dependent division cost: `cycles = "2 + 36 * (n != 0)"` with `n` the divisor register. The documentation expresses timing as per-class stall counts, so no pipeline-hazard primitive (load-use, back-to-back loads) was needed. A core whose manual describes such hazards, as the Cortex-M manuals do, is still untested.

### Results (RTL: Verilated `ibex_top`, same firmware binary and markers)

Zero wait states:

| Workload | RTL | Model | Error |
|---|---:|---:|---:|
| alu | 2417 | 2417 | 0.000 % |
| shift | 786 | 786 | 0.000 % |
| mem | 4373 | 4373 | 0.000 % |
| branch | 4357 | 4357 | 0.000 % |
| muldiv | 3335 | 3413 | +2.339 % |
| call | 1437 | 1437 | 0.000 % |
| crc | 10004 | 10004 | 0.000 % |
| sort | 6274 | 6274 | 0.000 % |
| fib | 4083 | 4083 | 0.000 % |
| matmul | 8036 | 8036 | 0.000 % |
| **total** | 45102 | 45180 | **+0.17 %** |

| fetch / data wait states | Total error | Worst workload |
|---|---:|---:|
| 0 / 0 | +0.17 % | 2.34 % (muldiv) |
| 0 / 1 | +0.16 % | 2.34 % (muldiv) |
| 1 / 0 | -2.52 % | 10.97 % (call) |
| 2 / 3 | +1.28 % | 20.77 % (matmul) |
| 4 / 4 | -5.15 % | 15.88 % (call) |

### Findings

1. **Division latency.** The only miss at zero wait states is +78 cycles in `muldiv`, exactly one cycle per executed division (78 `divu`/`remu`). The manual's table column is "Stall Cycles" with 37 for long division, which gives 38 cycles per division by its own definition of a stall; the RTL takes 37. Either the 37 is the total latency or the table is off by one. Per the datasheet-only rule the model keeps the documented value (38). Division by zero was not exercised.
2. **Data wait states are modelled exactly**, as for PicoRV32: with fetch 0 / data 1 the error is the same 0.16 % as at zero wait states.
3. **Fetch wait states are not.** Errors reach 21 %, with both signs (the model overestimates loops dominated by loads and multiplies and underestimates branch- and jump-heavy code). The manual says only qualitatively that "the longer the instruction-side memory interface takes to receive data the longer the jump will stall" and that the prefetch buffer fetches "1 instruction per cycle if the instruction side memory system allows".
4. **The fetch result depends on a memory-protocol choice that the manual does not fix.** The harness memory accepts one transfer at a time, so a jump must wait for an in-flight prefetch to finish; a pipelined memory with the same latency would behave differently. A documentation-derived model needs the memory protocol stated, which a datasheet of a core alone does not do. This was not explored further (no pipelined-memory harness mode and no redirect-only fetch penalty in the description language).

### Practical notes

- The Ibex head used (`lowRISC/ibex`, 2026-12-11) has CHERIoT and ECC options. `ibex_core` needs an external register file, so the harness wraps `ibex_top`, with FuseSoC (installed in `venv/`) used only to resolve the file list (`ibex_sim/filtered.vc`).
- Ibex starts at `boot_addr + 0x80`. The firmware therefore has `_start` at `0x80000080` and a `j _start` at `0x80000000` (kept with `KEEP`, otherwise `--gc-sections` removes it), so the same binary boots on PicoRV32, Ibex and QEMU's `virt` (`scripts/smoke.sh`).
- Build with `bash ibex_sim/build_ibex.sh` (arguments: multiplier selection, branch-target ALU, writeback stage). Its Verilator output is very long; pipe it through `tail`.

## Step 3: Cortex-M3 from the Arm Technical Reference Manual

Source: `DDI0337H_cortex_m3_r2p0_trm.pdf`, section 3.3 "Instruction set summary" (Table 3-1, Cycles column, and 3.3.2 "Load/store timings"). The manual's cycle counts are "based on a system with zero wait states". Text was extracted with pypdf; the table extracted cleanly.

### What the manual contains and what the description language needed

The TRM gives more than per-class constants, so this step needed five new primitives (none were needed for PicoRV32 or Ibex):

| Manual content | Primitive added |
|---|---|
| P (pipeline refill) ranges from 1 to 3 cycles depending on alignment, width and speculation; SDIV/UDIV 2 to 12; SMULL/UMULL 3 to 5; SMLAL/UMLAL 4 to 7; IT may fold to zero cycles; CPSID/MRS 1 or 2 | **Range parameters** (`[[param]]` min/max with source). The plugin option `bound=min\|mid\|max` selects the value, so two runs give a documented lower and upper bound instead of one invented number |
| Conditional branch: 1 cycle, or 1 + P when taken | Taken-branch extra is an **expression** (`branch_taken_extra = "P"`) |
| LDM/STM/PUSH/POP: 1 + N; POP with PC: 1 + N + P | Operand `n = "reglist"`: number of registers in the `{...}` list |
| Neighbouring loads/stores pipeline: a load followed by a load or store whose address does not use the first load's destination register saves one cycle on the second (3.3.2) | **Pairing rules** (`[[pair]]`: prev, next, discount, independent), with a register-dependency check on the disassembly text |
| `POP {.., PC}` vs `POP`, `STR` with register vs immediate offset, `LDR PC` | Rules can match on the **whole disassembly text** (`text = "regex"`) in addition to the mnemonic |

Thumb-2 instructions are classified by mnemonic. QEMU's disassembly for Arm comes only from Capstone (`qemu_plugin_insn_disas` returned an empty string for Thumb without it). Capstone 5.0.3 was built from source into `~/local` (no root) and QEMU reconfigured with `--enable-capstone`; the scripts set `LD_LIBRARY_PATH` accordingly. Capstone prints no pseudo-instructions for Thumb (`mov.w`, `ldr.w`, `bl`, ...), unlike QEMU's RISC-V disassembler. After the rebuild all PicoRV32/Ibex results are unchanged.

### Check against the manual's own examples

`verification/m3_trm_check.py` runs 21 short sequences on QEMU `mps2-an385` (Cortex-M3) at `bound=min` and `bound=max` and compares them with what the manual states, including its worked examples:

| Test | Manual | Model min / max |
|---|---:|---:|
| `LDR R0,[R1]; LDR R1,[R2]` (worked example, 3.3.2) | 3 | 3 / 3 |
| `LDR R0,[R1,R2]; STR R0,[R3,#20]` (worked example) | 3 | 3 / 3 |
| `LDR R0,[R1,R2]; STR R1,[R3,R2]` (worked example) | 3 | 3 / 3 |
| `LDR R0,[R1,R5]; LDR R1,[R2]; LDR R2,[R3,#4]` (worked example) | 4 | 4 / 4 |
| eight-register `STM` (stated in 3.3.2) | 9 | 9 / 9 |
| `PUSH`/`POP` of 4 registers (1 + N) | 5 | 5 / 5 |
| `MUL`, `MLA` | 1, 2 | 1 / 1, 2 / 2 |
| `UDIV`, `UMULL` | 2-12, 3-5 | 2 / 12, 3 / 5 |
| `B` taken (1 + P) | 2-4 | 2 / 4 |
| `CMP`; `BNE` not taken; skipped `NOP` | 3 | 3 / 3 |
| `CMP`; `BEQ` taken (1 + 1 + P) | 3-5 | 3 / 5 |
| plus `ALU+LDR` (no pairing), `STR #imm`, `STR reg`, dependent loads, `LDM` x3 | | all as expected |

All 21 pass. This check is **partly circular**: the model was written from the same pages. It verifies the plugin mechanics (Thumb-2 classification, pairing with the dependency check, ranges, taken-branch detection, register-list counting), and the worked examples are independent statements against the general pairing rule. It does not show that the manual matches real silicon; there is no reference for this core here (no hardware, and the Arm cycle model is licensed).

### Inconsistencies and gaps found in the manual

1. **LDM of three elements:** the text gives the three-register case as 2+1+1 but states a total of 5; 2+1+1 is 4, and Table 3-1 gives `1 + N` = 4. The model uses 4.
2. **STR:** Table 3-1 lists STR as 2 cycles (footnote c: neighbouring loads/stores pipeline), while 3.3.2 says an immediate-offset STR is always one cycle. The model uses 1 for the immediate-offset form and 2 for the register-offset form, flagged `assumed`.
3. **LDR PC and table branches:** the table says `2 + P` and `2 + P`; the text gives minimums of five cycles (LDR PC) and six cycles (TBB), which equals P = 3. With `bound=min` the model gives 3 and 5.
4. **Ranges without formulas:** P (alignment, width, speculation), divide (leading ones and zeroes), long multiplies (operand size) cannot be computed from the manual; only bounds are possible.
5. **Table rows:** the conditional branch Cycles entry reads "1 or 1 + Pd"; "Pd" is not defined in the abbreviation list (footnote d explains the not-taken case). The TEQ row has no Cycles value in the extracted text (and uses `<op1>` where its neighbours use `<op2>`), likely a typo in the manual.
6. **Pipelining details are qualitative:** the manual says loads pipeline when possible, that totals are what is normally seen, and that some forms are generally at least two cycles. The model implements the stated rule (independent next LDR/STR, discount one cycle); other cases are not specified.

### Documented cycle bounds on the benchmark workloads

Same 10 firmware workloads (compiled for `-mcpu=cortex-m3 -mthumb -O2`), zero wait states:

| Workload | min cycles | max cycles | max / min |
|---|---:|---:|---:|
| alu | 2017 | 2419 | 1.20 |
| shift | 784 | 916 | 1.17 |
| mem | 3091 | 4117 | 1.33 |
| branch | 2723 | 3927 | 1.44 |
| muldiv | 765 | 1315 | 1.72 |
| call | 1226 | 1830 | 1.49 |
| crc | 6935 | 8987 | 1.30 |
| sort | 5504 | 6776 | 1.23 |
| fib | 4071 | 4613 | 1.13 |
| matmul | 5613 | 6767 | 1.21 |
| **total** | 32729 | 41667 | **1.27** |

The width of the interval (27 % overall, 72 % for the divide-heavy workload) is the uncertainty that the manual itself leaves, mainly P on taken branches and returns, the divide range, and IT folding. A purely documentation-derived Cortex-M3 model cannot be tighter than this without more information.

Coverage: 40 % of the executed instructions matched an explicit rule (conditional branches 17 %, loads 9 %, stores 5.5 %, multiply-accumulate 3.4 %, IT 2.3 %); the remaining 60 % are the 1-cycle default (ALU, moves, compares, shifts, logic), which is the manual's own default for those rows. Mnemonics using the default: add, adds, and, ands, asr, bic, cmp, eor, lsl, lsr, mov, movs, movw, mvn, orr, rsb, sbfx, sub, tst, plus `bkpt` (semihosting exit).

### Not modelled

Unaligned access penalties, store-buffer stalls, WFI/WFE waiting (W), barriers (B), interrupt entry and exit (12 cycles per the manual, 6 for tail-chaining), `LDR Rx!` (base update) rules, "LDR Rx,[PC,#imm] might add a cycle", flash or bus wait states, and the word-wide instruction fetch of 16-bit instructions. None is exercised by the test firmware except literal-pool loads (`LDR Rd,[PC,#imm]`), which are charged as ordinary loads.

### Reproduce

```bash
bash scripts/setup.sh                      # once: fetch and build QEMU (with Capstone), RTL harnesses, firmware
make -C fw_m3
MODEL=verification/reference/cortex_m3.toml python3 verification/m3_trm_check.py   # 21 checks against the manual
MODEL=verification/reference/cortex_m3.toml python3 scripts/m3_bench.py            # documented bounds and coverage
bash scripts/trace_m3.sh                   # how each instruction was classified
```

## Step 4: datasheet2timing agent (automatic extraction from the manual)

`agents.md` (repository root) defines the agent `datasheet2timing`: it reads manual pages and writes the TOML timing description plus a report. It was run once on the Cortex-M3 TRM, section 3.3 (PDF pages 32 to 37, selected by the coordinator of the extraction task), with an information barrier: it could not read the hand-written reference description or the expected values (both moved to `verification/`), only the page text, the format specification, other cores' descriptions as format examples, and two tools (`scripts/agent_check.sh`: schema, quotation check and coverage; `scripts/trace_m3.sh`: how each instruction is classified). The barrier is enforced by instruction, not technically.

Result (one run, about 9 minutes): `models/extracted/cortex_m3.toml` with 49 rules, 7 range parameters, 1 pairing rule, 6 rules plus the default marked `assumed`, and `models/extracted/cortex_m3_report.md` (row mapping, assumptions, 12 contradictions, not-modelled list, coverage).

Independent verification (not by the agent):

| Check | Result |
|---|---|
| Schema (`tmc.py`) | valid |
| Quotations (`scripts/check_sources.py`): every quoted fragment must occur in the manual text | 120 pieces from 58 sources, 0 missing (the shipped, redacted version has 120 hashed page references, 0 not found; see the README) |
| Worked examples of the manual (`verification/m3_trm_check.py`, 21 tests, both bounds) | 21 / 21 pass |
| Per-instruction cost vs the held-out reference, both bounds, 2 firmware images, after aligning the reference to the agent's reading of the STR contradiction | TRM-test image 287 / 287 equal; benchmark image 453 / 458 equal |
| Benchmark totals vs aligned reference | min 35275 vs 34161 (+3.3 %), max 43613 vs 43099 (+1.2 %) |

The remaining differences are three interpretation points, not extraction errors:

1. **Base-update loads (`LDR Rx!,[...]`)**: the manual says they are not normally pipelined. The agent added a rule that keeps them at 2 cycles; my reference let them pair. The agent follows the manual more closely than the reference (3 instructions, the main source of the 3 % difference).
2. **IT**: the reference treats folding as a range (0 to 1 cycle); the agent charges the table's 1 cycle and lists folding under "not modelled". The reference is more expressive here.
3. **STR with immediate offset**: Table 3-1 says 2, the prose says one cycle. The agent chose the table, flagged the contradiction and showed that both readings reproduce the manual's `LDR; STR #imm = 3` example. The reference chose the prose. Both are documented readings.

The agent also found contradictions that the reference notes did not list (12 versus 6 in my own review), among them the undefined `N` for LDRD/STRD, B and W having only a minimum, and the pipelining symmetry in footnote c versus the prose.

Two problems in the verification itself were found while evaluating the agent, both mine:

- My quote check flagged **11 sources in the hand-written reference** as not verbatim: they combined several table rows into one quotation (e.g. `'SMULL, UMULL 3 to 5'`). The numbers were right. The agent's quotations are verbatim, one per row.
- My first run of the TRM check reported 21 mismatches for the agent's model: the check assumed that the closing marker's `STR` costs 1 cycle, which is one reading of the manual's STR contradiction. The check now measures that overhead with an empty test and accepts either documented reading of the STR rows; with this fix the reference and the agent both pass.

Limits: a single run on a single document; the barrier is by instruction; the checks compare the agent with an author's reading of the same manual, not with silicon; the agent also assembled and disassembled its own probe instructions to validate regexes (allowed by `agents.md`).

Reproduce: `bash verification/run_trm_check.sh`, `bash verification/aligned_compare.sh`, `python3 scripts/check_sources.py models/extracted/cortex_m3.toml datasheets/DDI0337H_section_3_3.txt`.

## Results (step 1: PicoRV32)

Per-workload cycle counts, RTL (Verilator) versus QEMU plugin.

### Zero wait states, and data-only wait states

| Workload | RTL | QEMU plugin | Error |
|---|---:|---:|---:|
| alu | 6452 | 6452 | 0.000 % |
| shift | 3123 | 3123 | 0.000 % |
| mem | 10303 | 10303 | 0.000 % |
| branch | 22432 | 22432 | 0.000 % |
| muldiv | 5517 | 5517 | 0.000 % |
| call | 4100 | 4100 | 0.000 % |
| crc | 27833 | 27833 | 0.000 % |
| sort | 16953 | 16953 | 0.000 % |
| fib | 10900 | 10900 | 0.000 % |
| matmul | 36457 | 36457 | 0.000 % |
| **total** | 144070 | 144070 | **0.000 %** |

With one data wait state per load/store (fetch 0, data 1) the match stays exact on every workload (total 147864 vs 147864).

### Instruction-fetch wait states (finding)

| fetch / data wait states | Total error | Worst per-workload error | Signs |
|---|---:|---:|---|
| 0 / 0 | 0.000 % | 0.000 % | - |
| 0 / 1 | 0.000 % | 0.000 % | - |
| 1 / 0 | -0.55 % | 5.36 % (shift) | mixed |
| 2 / 3 | -0.90 % | 9.31 % (shift) | mixed |
| 4 / 4 | -2.23 % | 11.23 % (shift) | mixed |

Per-workload detail for fetch/data = 1/0: alu -2.30 %, shift +5.36 %, mem -3.82 %, branch +0.66 %, muldiv +1.34 %, call 0.00 %, crc 0.00 %, sort -2.08 %, fib -1.28 %, matmul -0.15 %.

Interpretation:
- The README table states its numbers for "a memory that can accommodate requests within one clock cycle". It says nothing about how fetch wait states combine with instruction execution, and the model of "each fetch costs its wait states extra" is wrong for PicoRV32.
- The errors have both signs, so no single constant fixes them: some workloads are underestimated (alu, mem, sort, fib), others overestimated (shift, muldiv, branch).
- **Hypothesis (not verified):** PicoRV32 fetches the next instruction while the current multi-cycle instruction executes, so part of the fetch latency is hidden behind long instructions (shifts, mul/div), and taken branches and jumps pay it in full. Confirming this needs the core's source or a datasheet statement, which this model deliberately does not use.
- Consequence: a purely documentation-derived model is exact only when the memory answers in one cycle. Any realistic flash with wait states needs either a core-specific fetch/prefetch model or calibration against a reference.

### Does the plugin drive the guest's clock?

`fw/timetest.c` reads the `virt` machine's `mtime` (10 MHz) around a loop while the plugin runs at a deliberately slow simulated clock of 100 kHz (so simulated time far exceeds host time):

| Run | Plugin cycles | Simulated time | Guest `mtime` delta | Ratio |
|---|---:|---:|---:|---:|
| 1 | 58030 | 580.3 ms | 578.4 ms | 0.997 |
| 2 | 58030 | 580.3 ms | 578.8 ms | 0.998 |
| 3 | 58030 | 580.3 ms | 574.2 ms | 0.990 |
| 4 | 58030 | 580.3 ms | 578.8 ms | 0.997 |

The guest-visible time follows the plugin's cycle time to within about 1 %. The deviation is bounded by the update quantum (default 1000 cycles = 10 ms at 100 kHz).

## Findings about the QEMU mechanism

1. **Time updates are asynchronous.** `qemu_plugin_update_ns()` queues the update with `async_run_on_cpu()` (`plugins/api-system.c`). It takes effect only after the vCPU leaves its execution loop, so a device read in the middle of a translation block can see a stale clock. For SIL Kit the plugin's own cycle counter (not QEMU's virtual clock) should therefore stamp bus transactions.
2. **Shutdown hang with a slow simulated clock.** With `hz=100k`, QEMU did not exit after the firmware's final store to the `sifive_test` finisher, because the plugin kept queuing time updates while the VM was stopping. Workaround implemented: the firmware writes marker value `0xFFFFFFFF` before exiting, which makes the plugin stop updating the clock. A proper fix would detect VM shutdown inside the plugin or in QEMU; not investigated.
3. **No icount needed.** The plugin controls time without `-icount`. Interaction with `-icount` was not tested.
4. **Taken branches** are detected at the start of the next translation block (a branch always ends a TB on RISC-V), by comparing the next TB's address with the fall-through address.

## Limits of this result

- PicoRV32 is the best case: a small, non-pipelined core with fixed cycle counts per instruction. The exact match shows that the method and the plugin machinery work. It says little about how large the error will be for a pipelined core such as a Cortex-M.
- Ten workloads and one memory configuration family (uniform wait states on the whole RAM). No flash/SRAM split, no MMIO latency, no interrupts, no compressed instructions, no `rdcycle`.
- The cost table was written from the README, but the RTL configuration (`ENABLE_MUL`, `ENABLE_DIV`, dual-port register file, two-stage shifter, no compressed ISA) was chosen to match the table's assumptions, and the README only gives MUL/DIV timing for those options.
- Simulation speed of the plugin was not measured.

## Reproduce

```bash
cd ~/Repositories/qemu_systemc
bash scripts/run_checks.sh      # rebuild plugin + firmware, run all checks
```

## Suggested next steps

1. Add a core-specific fetch/prefetch model if documentation for it exists, or keep reporting this error as the known limit of a datasheet-only model.
2. Measure the plugin's speed against stock QEMU and the `ips` plugin.
3. Move to a pipelined core (Cortex-M3/M4 from the ARM TRMs, validated later against the DesignStart cycle model or hardware) to see how the error grows.
4. Connect the MCU to the SystemC peripherals through SIL Kit, using the plugin's cycle counter as the timestamp for bus transactions.
