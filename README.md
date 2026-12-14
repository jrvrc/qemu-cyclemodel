# Cycle-cost timing for QEMU: a datasheet-driven plugin for microcontroller models

Project page: <https://github.com/jrvrc/qemu-cyclemodel>

QEMU executes firmware quickly but does not model how long instructions take: its `-icount` mode charges every instruction the same time. This repository contains

- a **QEMU plugin** (`plugin/cyclemodel.c`) that charges every executed instruction a number of clock cycles taken from a **timing description** file and advances QEMU's virtual clock accordingly;
- **timing descriptions** for three cores, written from their documentation: PicoRV32, Ibex (RISC-V) and Cortex-M3 (Arm);
- an **agent** (`agents.md`, `datasheet2timing`) that reads the timing information from a manual and writes such a description;
- **validation**: the same firmware runs on QEMU with the plugin and on the cores' RTL (Verilator) for PicoRV32 and Ibex; for Cortex-M3, where no RTL or hardware is available, the plugin is checked against the manual's own worked examples and against an independently written reference description.

The longer-term goal is to connect such a microcontroller model to loosely-timed SystemC peripheral models through Vector SIL Kit (see `docs/research_options.md`). A first, **observe-only** step is implemented in `silkit/`: the plugin publishes bus transactions over SIL Kit and a SystemC participant drives any TLM-2.0 target, logging the plugin's per-access cycle charge and the model's annotated delay for comparison. QEMU does not yet wait for the model's delay (closed-loop coupling is not implemented).

## Measured effect of the plugin

The plugin does **not** copy a SystemC model's delay: the SIL Kit link is observe-only, so the agreement below is configured, not automatic. It also does not guarantee exact datasheet timing. What it does is charge every instruction its documented cost (loads/stores, multiply/divide, branches, pipeline refills, memory wait states) and advance QEMU's virtual clock, so guest time and bus-transaction timestamps reflect the core instead of one flat cycle per instruction. How close it gets depends on the document: exact against PicoRV32 RTL at zero wait states, but up to about 11 % (PicoRV32) and 21 % (Ibex) off where the manual is silent about fetch wait states, and only ranges for Cortex-M3 (see [Results](#results)).

The measurement uses the same firmware, the same SystemC peripheral (64-byte window, 10 ns `b_transport`), the same 100 MHz clock and the same 48 accesses, through the same SIL Kit bridge. The baseline is the plugin with `models/flat.toml`: one cycle per instruction and no memory wait states, which is the granularity of QEMU's `-icount`. Stock QEMU has no SIL Kit path of its own, so this is the timing-less baseline. The second run uses `models/picorv32.toml` plus one wait-state cycle per peripheral access:

| Metric | Flat 1-cycle (icount-like) | PicoRV32 datasheet |
|---|---:|---:|
| total guest cycles | 251 | 1009 |
| total guest time | 2.510 us | 10.090 us |
| first peripheral access | 180 ns | 660 ns |
| last peripheral access | 2350 ns | 9520 ns |
| access window | 2170 ns | 8860 ns |
| plugin charge per access | 0 ns | 10 ns |
| SystemC delay per access | 10 ns | 10 ns |
| plugin vs model, total | -480 ns | 0 ns (48/48 within 1 ns) |

Without instruction-level costs QEMU makes the guest **4.02x faster** and compresses the peripheral access window by **4.08x**, and it charges nothing for bus accesses. With the PicoRV32 description the guest takes 10.09 us instead of 2.51 us and the 10 ns per-access charge matches the model exactly. This is realistic, provenance-backed timing at QEMU speed, not universal cycle accuracy. Reproduce with `bash silkit/run_comparison.sh` (see [SIL Kit and SystemC](#sil-kit-and-systemc-observe-only)).

## Contents

1. [Measured effect of the plugin](#measured-effect-of-the-plugin)
2. [Quick start](#quick-start)
3. [Using the plugin](#using-the-plugin)
4. [The timing description format](#the-timing-description-format)
5. [Adding a core](#adding-a-core)
6. [SIL Kit and SystemC (observe-only)](#sil-kit-and-systemc-observe-only)
7. [The datasheet2timing agent](#the-datasheet2timing-agent)
8. [Results](#results)
9. [Findings](#findings)
10. [Limitations](#limitations)
11. [Repository layout](#repository-layout)
12. [Versions and licences](#versions-and-licences)

## Quick start

Tested on Ubuntu 24.04 (WSL2). No root is needed except for system packages:

```bash
sudo apt install -y build-essential ninja-build pkg-config libglib2.0-dev libpixman-1-dev \
    libslirp-dev zlib1g-dev flex bison python3-venv python3-pip \
    gcc-riscv64-unknown-elf gcc-arm-none-eabi verilator

bash scripts/setup.sh        # fetches and builds Capstone, QEMU 11.1.4, PicoRV32, Ibex, the plugin,
                             # the Verilator harnesses and the firmware (QEMU takes ~20 minutes)
bash scripts/run_checks.sh   # runs every check described under "Results"
```

`setup.sh` runs in stages (`bash scripts/setup.sh qemu`, `... plugin`, see its header) and skips what is already done. Everything is fetched into this directory or into `~/local` (Capstone). QEMU is linked against `~/local/lib/libcapstone.so`; the scripts export `LD_LIBRARY_PATH` accordingly, do the same when you start QEMU yourself.

Why Capstone: QEMU's plugin API gets the disassembly text of Arm instructions only from Capstone (without it `qemu_plugin_insn_disas` returns an empty string for Thumb). RISC-V needs no Capstone for the plugin, but the same QEMU build is used for both.

## Using the plugin

The plugin works with QEMU system emulation (`-plugin ...`). Compile a timing description (TOML) to the flat format the plugin reads, then pass it with `model=`:

```bash
python3 scripts/tmc.py models/picorv32.toml -o /tmp/picorv32.tm            # validate + compile

export LD_LIBRARY_PATH=$HOME/local/lib
# RISC-V (QEMU "virt"): firmware loaded at 0x80000000
build-qemu/qemu-system-riscv32 -M virt -bios none -nographic -m 16M -cpu rv32 \
    -kernel fw/bench.elf -monitor none -serial none \
    -plugin plugin/libcyclemodel.so,model=/tmp/picorv32.tm,marker=0x800FFFF0 -d plugin -D /dev/stdout

# Arm Cortex-M3 (QEMU "mps2-an385"), documented lower bound (bound=min) or upper bound (bound=max)
python3 scripts/tmc.py models/extracted/cortex_m3.toml -o /tmp/cortex_m3.tm
build-qemu/qemu-system-arm -M mps2-an385 -cpu cortex-m3 -nographic -kernel fw_m3/bench_m3.elf \
    -monitor none -serial none -semihosting-config enable=on,target=native \
    -plugin plugin/libcyclemodel.so,model=/tmp/cortex_m3.tm,marker=0x2000FFF0,bound=min -d plugin -D /dev/stdout
```

Convenience wrappers: `scripts/run_qemu.sh` (RISC-V) and `scripts/m3.sh <elf> bound=min|max` (Cortex-M3); both take the timing description from the environment variable `MODEL=<description.toml>` (RISC-V default: `models/picorv32.toml`, Cortex-M3: no default).

### Plugin arguments

| Argument | Meaning |
|---|---|
| `model=<file.tm>` | compiled timing description (required) |
| `hz=<N[k\|m\|g]>` | core clock; overrides the description (default 100 MHz). Guest time = cycles / clock |
| `bound=min\|mid\|max` | value used for range parameters (default `min`); two runs give a documented lower and upper bound |
| `wait=<base>:<size>:<fetch_ws>:<data_ws>` | wait states per memory transfer in an address range (repeatable); fetch wait states are added to every instruction fetched from the range, data wait states to loads/stores |
| `marker=<addr>` | a 32-bit store to this address logs `MARK <value> <cycles>`; used to measure intervals in firmware. The value `0xFFFFFFFF` also stops the plugin from driving virtual time (needed before the firmware exits, see below) |
| `quantum=<cycles>` | cycles between virtual-clock updates (default 1000) |
| `timectl=on\|off` | drive QEMU's virtual clock from the cycle count (default on) |
| `report=on` | at exit print executed instructions per rule (`RULE name n`) and the mnemonics that used the default cost (`UNMATCHED`) |
| `trace=on` | print the classification of every translated instruction to stderr (`TRANS pc text rule=... cost=...`) |

At exit the plugin prints `CYCLES total=<cycles> insns=<n> time_ns=<ns>`.

### Notes on time control

- The plugin sets guest-visible time with `qemu_plugin_update_ns()`. QEMU executes that **asynchronously** (it queues the update on the vCPU), so a device access in the middle of a translation block can still see a slightly stale clock. The plugin's own cycle counter is exact at every instruction; use it, not QEMU's clock, to timestamp bus transactions.
- With a slow simulated clock QEMU may fail to exit if the plugin keeps queuing updates while the VM shuts down. Write `0xFFFFFFFF` to the marker address before the final exit; the test firmware does this (`fw/crt0.S`, `fw_m3/startup.S`).
- `-icount` is not needed and its combination with the plugin was not tested.

## The timing description format

A description is a TOML file; `scripts/tmc.py` validates it (unknown keys, missing sources, bad regexes or expressions) and compiles it. Every rule carries a `source`, and values that were inferred rather than stated are marked `assumed = true`.

```toml
core = "example"
hz = "100m"
default = 1                       # cost of instructions matched by no rule
default_source = "..."            # why
default_assumed = true

[[param]]                         # a documented RANGE, not a formula
name = "P"                        # usable by name in expressions
min = 1
max = 3
source = "'verbatim quotation from the datasheet' (page)"

[[rule]]                          # rules are tried in file order, the first match wins
name = "load"
mnemonic = "^ldr(b|h)?(\\.w)?$"   # regex on the first token of the disassembly
text = "\\bpc\\b"                 # optional regex on the whole text (with mnemonic: both must match)
match = [[0x7f, 0x03]]            # or: instruction-word mask/value pairs (encoding-based)
cycles = "2 + P"                  # integer or expression
n = "reglist"                     # operand n: "reglist" | "last" | "imm:lsb:width" | "reg:lsb:width"
branch_taken_extra = "P"          # conditional branch: cycles = not taken; this is added when taken
mem = true                        # load/store: data wait states apply, marker watched
source = "..."                    # required
assumed = false

[[pair]]                          # neighbouring instructions that pipeline
name = "load_pipelining"
prev = ["load"]                   # rules of the first instruction
next = ["load", "store_reg"]      # rules of the following instruction
discount = 1                      # cycles removed from the following instruction
independent = true                # only if its address does not use the first one's destination register
source = "..."
```

- **Expressions:** integers, `n`, parameter names, `+ - * / % << >> & | ^ == != < > <= >=`, parentheses; comparisons give 0 or 1. Example: `"2 + 36 * (n != 0)"` (Ibex division: 2 cycles if the divisor `n` is zero, otherwise 38).
- **Operand `n`:** a field of the encoding (`imm:20:5`, `reg:20:5`; a register operand is read at run time), the last disassembly operand (`last`), or the number of registers in a `{...}` list (`reglist`).
- **Disassembly text** comes from QEMU's disassembler: RISC-V prints pseudo-instructions (`mv`, `j`, `ret`, `bnez`), Capstone's Thumb output has none but uses `.w` suffixes (`ldr.w`, `mov.w`) and `s` for flag-setting forms. Use `trace=on` (`scripts/trace.sh`, `scripts/trace_m3.sh`) to see the exact text before writing regexes.
- Descriptions for the three cores: `models/picorv32.toml` (encodings), `models/picorv32_mn.toml` (the same costs by mnemonic), `models/ibex_small.toml`, `models/extracted/cortex_m3.toml`.

## Adding a core

1. **Get the documentation text.** `venv/bin/python scripts/extract_pages.py manual.pdf <first> <last> datasheets/<name>.txt` (PDF page numbers, page markers are added). Select only the pages with timing information (instruction cycle tables, pipeline description, memory timing); the agent's context is limited.
2. **Write the description**, either by hand (see above) or with the agent (next section).
3. **Look at what it covers:** `MODEL=... bash scripts/trace_m3.sh` (or `scripts/trace.sh`) shows the rule and cost of every translated instruction; `report=on` lists executed instructions per rule and the mnemonics that fell through to the default.
4. **Validate.** If the core has RTL, run the same firmware on both and compare marker intervals (`scripts/validate.sh`, see `rtl/` and `ibex_sim/` for the two harnesses and `fw/` for the firmware conventions: marker store, exit store). If it has no RTL or hardware, execute the manual's worked examples (`verification/m3_trm_check.py` shows how: short sequences between markers, expected values quoted from the manual) and report the `bound=min`/`max` interval instead of a single number.

## SIL Kit and SystemC (observe-only)

`silkit/` connects stock QEMU to a SystemC TLM-2.0 model through Vector SIL Kit. The QEMU plugin publishes one record per bus access (address, size, value, the plugin's cycle count and the cycles it charged for the access); a SystemC participant forwards the transaction to any TLM target and logs both timings. The end-of-run marker is returned to the plugin, which waits for it before shutting down, and `scripts/compare_silkit_timing.py` reports the difference.

This is **observe-only**: QEMU does not wait for the SystemC delay, so the model cannot change guest timing yet. The interface is a plain TLM initiator socket, so any `b_transport` model can replace the demo memory.

SIL Kit and SystemC are not distributed; install them yourself (SIL Kit from <https://github.com/vectorgrp/sil-kit>, SystemC from Accellera). Then:

```bash
export SILKIT_ROOT=/opt/SilKit        # contains include/ and lib/libsilkit.so
SILKIT_ROOT=$SILKIT_ROOT bash scripts/build_plugin.sh
cmake -S silkit -B silkit/build && cmake --build silkit/build
bash silkit/run_demo.sh
```

The demo maps a synthetic 64-byte window at `0x80100000`, charges one wait-state cycle per access (`wait=`) and gives the model 10 ns latency, so the two timings should agree. Plugin options are `silkit=<name>`, `silkit-uri=`, `silkit-topic=`, `silkit-log=` and `io=<base>:<size>` (repeatable); without `io=`, real MMIO accesses are forwarded. The run writes `silkit/run/systemc.jsonl` and `silkit/run/qemu.jsonl`; `scripts/compare_silkit_timing.py` joins them and reports the timing difference. `fw/silkit_demo.c` is the test firmware. See `silkit/README.md` for the wire format and the closed-loop direction. The measured flat-versus-datasheet effect is summarized at the [top of this file](#measured-effect-of-the-plugin); `bash silkit/run_comparison.sh` reproduces it.

## The datasheet2timing agent

`agents.md` specifies the agent: role, the information it may use, the description format, tools, procedure, done criteria and how its output is verified. Any LLM agent with file and shell access can run it; give it `agents.md` and the task parameters. The prompt used in the experiment below was, in short: *"You are the `datasheet2timing` agent; your specification is the section `datasheet2timing` of `agents.md`; datasheet text = `datasheets/DDI0337H_section_3_3.txt`; core name `cortex-m3`; write `models/extracted/cortex_m3.toml` and `models/extracted/cortex_m3_report.md`; obey the information barrier; reply with a summary of what you verified."*

The agent has two tools: `scripts/agent_check.sh <model.toml>` (schema, quotation check, coverage on two Cortex-M3 firmware images) and `scripts/trace_m3.sh`. It never sees `verification/`. To run it on another core, add equivalent firmware images and adapt the two scripts' firmware list.

Verification of its output is separate from the agent (`agents.md`, *Verification*): `scripts/check_sources.py` (every quotation must occur in the datasheet text), `verification/compare_models.py` and `verification/aligned_compare.sh` (comparison with a held-out hand-written reference), `verification/run_trm_check.sh` (the manual's worked examples).

### Sources: page references instead of quotations

The agent works with verbatim quotations in its `source` fields, because that is what makes its provenance checkable. Vendor manuals are copyrighted, so the descriptions **shipped in this repository contain no quotations**: `scripts/redact_sources.py model.toml datasheet.txt out.toml` replaces each quoted fragment by `[p.<PDF page> #<hash>]`, where the hash (first 12 hex digits of the SHA-256 of the normalised text) identifies the quoted words on that page. `scripts/check_sources.py` accepts both forms: it finds quotations in the datasheet text, and it recomputes the hashes of all word sequences on the cited page and checks that each reference is among them. Anyone who owns the manual can therefore verify the shipped description (`extract_pages.py`, then `check_sources.py models/extracted/cortex_m3.toml datasheets/DDI0337H_section_3_3.txt`: 120 references, 0 not found), without the repository reproducing the vendor's text. A hash only proves that some passage exists on that page; whether the agent interpreted it correctly is what the comparison against the reference is for. The agent's original, quoted output is kept locally as `*.verbatim.toml` / `*.verbatim.md` (not distributed); the hand-written reference and the report paraphrase the manual instead of quoting it.

## Results

All numbers below come from `scripts/run_checks.sh` and the scripts it calls. `docs/validation.md` contains the full log with per-workload tables.

Test firmware: 10 workloads (`fw/bench.c`: ALU, shifts, loads/stores, branches, multiply/divide, indirect calls, CRC32, insertion sort, recursive Fibonacci, 8x8 matrix product), measured between marker stores.

### PicoRV32 (RV32IM, non-pipelined): timing description from the README's cycle table, validated against Verilator RTL

Cycles per instruction from the PicoRV32 README ("Cycles per Instruction Performance", zero-wait memory). Error = plugin versus RTL, per-workload interval; the RTL was **not** used to tune the table.

| fetch / data wait states | total error | worst workload |
|---|---:|---:|
| 0 / 0 | 0.000 % | 0.000 % |
| 0 / 1 | 0.000 % | 0.000 % |
| 1 / 0 | -0.55 % | 5.36 % |
| 2 / 3 | -0.90 % | 9.31 % |
| 4 / 4 | -2.23 % | 11.23 % |

Exact when memory answers in one cycle and for data wait states. Instruction-fetch wait states are modelled as "each fetch costs its wait states extra", which is wrong for this core (the manual only gives the zero-wait table); the errors have both signs.

### Ibex ("small" configuration, 2-stage pipeline): description from the "Pipeline Details" stall table, validated against Verilator RTL

| fetch / data wait states | total error | worst workload |
|---|---:|---:|
| 0 / 0 | +0.17 % | 2.34 % (muldiv) |
| 0 / 1 | +0.16 % | 2.34 % (muldiv) |
| 1 / 0 | -2.52 % | 10.97 % |
| 2 / 3 | +1.28 % | 20.77 % |
| 4 / 4 | -5.15 % | 15.88 % |

At zero wait states 9 of 10 workloads match exactly. The only miss is one cycle per division (the manual's "37" appears to be the total latency, not the stall count; the description keeps the documented value). Fetch wait states are again not modelled correctly; the result also depends on the harness memory protocol (one outstanding transfer), which the manual does not specify.

### Cortex-M3 (Arm DDI 0337H, section 3.3): documented cycle bounds, no RTL or hardware reference

The manual gives ranges instead of formulas (pipeline refill `P` = 1 to 3, divide 2 to 12, long multiplies 3 to 5/4 to 7, IT folding), so the plugin reports a lower and an upper bound:

| Workload | min cycles | max cycles |
|---|---:|---:|
| alu | 2017 | 2419 |
| shift | 784 | 916 |
| mem | 3091 | 4117 |
| branch | 2723 | 3927 |
| muldiv | 765 | 1315 |
| call | 1226 | 1830 |
| crc | 6935 | 8987 |
| sort | 5504 | 6776 |
| fib | 4071 | 4613 |
| matmul | 5613 | 6767 |
| **total** | **32729** | **41667** |

(Hand-written reference description `verification/reference/cortex_m3.toml`; the agent-extracted description gives 35275 / 43613, see below.) The interval is about 27 % wide in total and 72 % for the divide-heavy workload: this is the uncertainty the manual itself leaves.

The manual's worked examples (`LDR R0,[R1]; LDR R1,[R2]` = 3 cycles, the three-load sequence = 4, an eight-element STM = 9, `PUSH`/`POP` = 1 + N, taken and not-taken branches, and so on; 21 tests) pass for **both** the hand-written reference and the agent-extracted description. This check is partly circular (the descriptions were written from the same pages); it tests the plugin mechanics (Thumb-2 classification, pairing, ranges, register-list counting, taken-branch detection) and the pairing rule against independent examples, not the manual against silicon.

### The datasheet2timing agent on the Cortex-M3 manual

One run, about 9 minutes, information barrier by instruction. Output: 49 rules, 7 range parameters, 1 pairing rule, a report with 12 contradictions found in the manual.

| Check (independent of the agent) | Result |
|---|---|
| Schema | valid |
| Quotations occur in the manual text | 120 pieces from 58 sources, 0 missing (shipped version: 120 hashed page references, 0 not found) |
| Manual's worked examples (21, both bounds) | 21 / 21 |
| Per-instruction cost vs the reference, aligned to the agent's reading of the STR contradiction | 287/287 equal (TRM-test image), 453/458 equal (benchmark image) |
| Benchmark totals vs the aligned reference | min 35275 vs 34161 (+3.3 %), max 43613 vs 43099 (+1.2 %) |

The remaining differences are interpretation points: the agent keeps base-update loads (`LDR Rx!,[...]`) out of pipelining as the manual says (the reference was less faithful); it charges `IT` 1 cycle and lists folding as not modelled (the reference models it as a range); and for `STR` with immediate offset (table: 2, prose: one cycle) it chose the table and flagged the contradiction. The agent's quotations were verbatim, one per table row; 11 sources of the hand-written reference were found by the same checker to combine several rows into one quotation.

### Time control

At a simulated 100 kHz core clock the guest's `mtime` (QEMU `virt`) advanced 574 to 579 ms over 580 ms of plugin time (ratio 0.990 to 0.998), bounded by the update quantum. `scripts/exit_check.sh` checks that QEMU exits cleanly at 100 MHz, 1 MHz and 100 kHz.

## Findings

**About the plugin mechanism (QEMU)**
- `qemu_plugin_update_ns()` is asynchronous (see *Notes on time control*); timestamp bus transactions with the plugin's cycle counter.
- Arm disassembly in the plugin API requires Capstone.
- Plugin time control works without `-icount`.

**About the documentation of the three cores**
- PicoRV32: the cycle table assumes one-cycle memory and says nothing about how fetch wait states combine with execution.
- Ibex: "Division: stall 1 or 37" leads to 38 cycles by the manual's own definition of a stall; the RTL takes 37. Memory-protocol assumptions for wait states are not stated.
- Cortex-M3 (12 points in `models/extracted/cortex_m3_report.md`), among them: the prose gives a three-register `LDM` as 2+1+1 but states 5 cycles (Table 3-1 says 1 + N = 4); `STR` is 2 cycles in the table but one cycle in the prose; `LDR PC` and `TBB` cost `2 + P` in the table but the text gives minimums of five and six cycles; `Pd` is used but never defined; the TEQ row has no cycle count; `N` is undefined for LDRD/STRD; B and W have only a minimum.

**About the method**
- Datasheet-derived timing is exact only where the document is complete (PicoRV32 zero-wait memory, Ibex stall table). Where it is silent (fetch wait states) the error is up to 11 % (PicoRV32) and 21 % (Ibex).
- Cross-checking two forms of the same description (encodings versus mnemonics) found a plugin bug that unit expectations missed. A quotation checker found non-verbatim quotations in a hand-written description.

## Limitations

- **No timing reference for Cortex-M3:** no hardware and no licensed Arm cycle model were available, so only documented bounds and the manual's worked examples are reported.
- **Wait states:** fetch wait states are modelled as a per-instruction charge (wrong for the two RISC-V cores, see Results); caches, flash accelerators, store buffers, bus contention, DMA, interrupt entry/exit, unaligned-access penalties and the 16-bit instruction fetch of Thumb are not modelled.
- **Single hart.** The plugin keeps global state for one core.
- **One agent run** on one document; the barrier is by instruction; the checks compare the agent with the author's reading of the same manual.
- **Plugin speed** was not measured. Every instruction gets inline counter updates; instructions with run-time costs (taken branches, register-dependent costs, loads/stores) use callbacks.
- **The SIL Kit/SystemC link is observe-only.** The plugin publishes transactions but does not wait for the model's delay, so guest timing is not coupled to SystemC yet; blocking per access, interrupts and closed-loop delay feedback are not implemented. Design notes are in `docs/research_options.md`.
- `scripts/setup.sh` is the consolidation of the steps used in this project (see *Versions*).

## Repository layout

```
README.md             this file
LICENSE.md, LICENSES/, NOTICE   licensing (per file: GPL-2.0-or-later for the plugin, Apache-2.0 otherwise)
agents.md             the datasheet2timing agent
plugin/               cyclemodel.c: the QEMU plugin; silkit_bridge.*: the SIL Kit part (GPL-2.0-or-later)
silkit/               SystemC participant (TLM initiator), demo model, CMake, run_demo.sh, run_comparison.sh
models/               timing descriptions: picorv32.toml, picorv32_mn.toml, ibex_small.toml, flat.toml (baseline)
models/extracted/     description and report written by the agent for the Cortex-M3
fw/                   RISC-V test firmware (bench.c workloads, silkit_demo.c, startup, linker script)
fw_m3/                Cortex-M3 test firmware (startup, TRM worked examples, benchmark build)
rtl/                  Verilator harness for PicoRV32
ibex_sim/             Verilator harness for Ibex (wrapper, memory model, source generation)
scripts/              setup, checks, validation, tools (see below)
verification/         held-out checks for the agent: reference description, worked-example check, comparison
datasheets/           datasheet text for the agent (not shipped, see datasheets/README.md)
docs/validation.md    detailed validation log
docs/research_options.md   alternatives to QEMU timing and the SIL Kit design notes
```

Main scripts: `setup.sh` (fetch/build), `run_checks.sh` (all checks), `tmc.py` (validate/compile a description), `validate.sh` / `sweep.sh` (plugin versus RTL, `CORE=picorv32|ibex`), `equiv.sh` (encoding versus mnemonic description), `exit_check.sh` (time control), `m3.sh` / `m3_bench.py` (Cortex-M3 runs and bounds), `trace.sh` / `trace_m3.sh` / `coverage.sh` (classification and coverage), `check_sources.py` / `redact_sources.py` / `agent_check.sh` (agent tools and source references), `extract_pages.py` (datasheet pages to text), `compare_silkit_timing.py` (plugin versus SystemC timing), `summarize_silkit_run.py` (flat versus datasheet run).

## Versions and licences

Pinned by `scripts/setup.sh`: QEMU 11.1.4, Capstone 5.0.3, PicoRV32 at `ef203c2`, Ibex at `741f02a`, FuseSoC 2.4.3. Used from the system: Verilator 5.020, `riscv64-unknown-elf-gcc` 13.2.0, `arm-none-eabi-gcc` 13.2.1, Python 3.12. The SIL Kit comparison was measured with SIL Kit 5.0.8, SystemC 3.0.3 and xPack `riscv-none-elf-gcc` 15.2.0; these are supplied by the user (see `silkit/README.md`).

This repository is licensed per file (see [`LICENSE.md`](LICENSE.md), [`LICENSES/`](LICENSES/) and [`NOTICE`](NOTICE)):

- `plugin/cyclemodel.c`, `plugin/silkit_bridge.{h,cpp}`: **GPL-2.0-or-later** (built against QEMU's GPL plugin API and follows QEMU's `ips.c` plugin);
- `ibex_sim/ibex_wrap.sv`: **Apache-2.0**, copyright lowRISC contributors (adapted from the Ibex project);
- everything else: **Apache-2.0**.

QEMU, Capstone, PicoRV32, Ibex, FuseSoC, SIL Kit and SystemC are fetched or installed separately, not distributed, and keep their own licenses. The Arm Cortex-M3 Technical Reference Manual (DDI0337H) is Arm's copyright and is not included; the agent works on text extracted from your own copy, and the shipped descriptions cite it only by page and hashed reference.
