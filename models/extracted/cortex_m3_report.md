# cortex-m3 timing description: extraction report

Source: ARM DDI 0337H, section 3.3 (PDF pages 32-37), `datasheets/DDI0337H_section_3_3.txt`.
Output: `models/extracted/cortex_m3.toml`. Costs are for zero wait states (page 32).

## Summary

- 49 rules, 7 range parameters, 1 pairing rule, 6 rules marked `assumed`, plus the default cost (assumed).
- Parameters: `P` (pipeline refill, 1 to 3), `MULL` (3 to 5), `MLAL` (4 to 7), `DIV` (2 to 12), `CPS`, `MRS`, `MSR` (each 1 to 2).
- `agent_check.sh`: schema valid, 58 sources, 120 quoted pieces, 0 not found in the datasheet text. The only warning is the default source, which has no quotation because the document states no default (marked assumed).
- Mnemonic regexes were checked against the disassembly trace of both firmware images and against a probe of every instruction form I could assemble (Capstone output for forms the images never execute), including IT-conditional suffixes (`ldrne`, `bxhi`, `popeq`).

## Row mapping

| Document row (Table 3-1 / prose) | Rule or parameter |
|---|---|
| MOV, MOVW, MOVT, MVN | `mov` |
| MOV PC, Rm (1 + P) | `mov_pc` |
| ADD, ADC, ADR, SUB, SBC, RSB | `add_sub` |
| ADD PC, PC, Rm (1 + P) | `add_pc` |
| MUL (1) | `mul` |
| MLA, MLS (2) | `mla_mls` |
| SMULL, UMULL (3 to 5) | `mull`, param `MULL` |
| SMLAL, UMLAL (4 to 7) | `mlal`, param `MLAL` |
| SDIV, UDIV (2 to 12) | `div`, param `DIV` |
| SSAT, USAT | `saturate` |
| CMP, CMN | `compare` |
| AND, EOR, ORR, ORN, BIC, TST | `logical` |
| TEQ (no cycles in the table) | `teq` (assumed) |
| LSL, LSR, ASR (immediate and register) | `shift` |
| ROR, RRX | `rotate` |
| CLZ | `clz` |
| LDR, LDRH, LDRB, LDRSH, LDRSB, LDRT, LDRHT, LDRBT, LDRSHT, LDRSBT, LDR PC-relative (2c) | `load` |
| Base-update LDR (prose, page 36) | `load_update` |
| LDR PC, [...] (2c + P) | `ldr_pc` |
| LDRD, STRD (1 + N) | `ldrd`, `strd` |
| LDM (1 + N) / LDM with PC (1 + N + P) | `ldm` / `ldm_pc` |
| STR, STRH, STRB, STRT, STRHT, STRBT (2c) | `store` (assumed, see contradictions) |
| STM (1 + N) | `stm` |
| PUSH, PUSH with LR (1 + N) | `push` |
| POP (1 + N) / POP with PC (1 + N + P) | `pop` / `pop_pc` |
| LDREX, LDREXH, LDREXB | `ldrex` |
| STREX, STREXH, STREXB | `strex` |
| CLREX | `clrex` |
| B<cc> (1 or 1 + Pd) | `bcc` (cycles 1, `branch_taken_extra` P) |
| CBZ, CBNZ (1 or 1 + Pd) | `cbz` |
| B, BL, BX, BLX (1 + P) | `b`, `bl`, `bx`, `blx` |
| TBB, TBH (2 + P) | `tbb_tbh` (assumed) |
| IT (1e) | `it` |
| CPSID, CPSIE (1 or 2) | `cps`, param `CPS` |
| MRS (1 or 2) / MSR (1 or 2) | `mrs`, param `MRS` / `msr`, param `MSR` |
| SVC, BKPT (-) | not modelled (default cost) |
| SXTH, SXTB, UXTH, UXTB | `extend` |
| UBFX, SBFX, BFC, BFI | `bitfield` |
| REV, REV16, REVSH, RBIT | `reverse` |
| SEV, NOP | `nop_sev` |
| WFE, WFI (1 + W) | `wfe_wfi` (assumed) |
| ISB (1 + B) | `isb` (assumed) |
| DMB, DSB (1 + B) | `dmb_dsb` (assumed) |
| Load/store pipelining (prose, page 37) | pair `load_pipelining` |
| P range 1 to 3 | param `P` |

## Assumptions

- **default = 1 (`default_assumed`)**: the document states no default; nearly all unmapped data-processing rows are 1 cycle.
- **`tbb_tbh` = 2 + P**: table row chosen over the prose total (see contradictions).
- **`store` = 2**: table value chosen over the prose statement that an immediate-offset STR is one cycle (page 36). Pipelining after an LDR gives the documented 1-cycle effect.
- **`teq` = 1**: the TEQ row has no Cycles entry; inferred from the TST row.
- **`wfe_wfi` = 1**: W (cycles spent waiting) has no documented range, so no wait time is charged.
- **`isb` = 1 + P**: B has no maximum; the stated minimum for ISB is a pipeline refill, so B = P is the lower bound.
- **`dmb_dsb` = 1**: B has no maximum; the stated minimum for DSB/DMB is zero, so B = 0 is the lower bound.
- **`ldrd`/`strd` = 3**: N for the "Rd, Rd" forms is not defined; two registers give 1 + 2 = 3, which the prose (page 37) also gives for the unstalled case. Not marked assumed because the prose states the value.
- **Pairing scope**: LDREX and STREX are included as first and following instruction because the document says they pipeline like LDR (page 37). Base-update loads (`load_update`) are kept out of the pairing because the document says they are not normally pipelined (page 36). LDM/STM/LDRD/STRD, loads to PC and TBB/TBH are excluded (the document calls them non-pipelinable or blocking). STR is only a following instruction, never a first one (the document says nothing can be pipelined after a store).

## Contradictions and ambiguities in the document

1. **STR immediate.** Prose (page 36): an immediate-offset STR is always one cycle. Table (page 34): STR costs 2 (footnote c: neighbouring loads and stores pipeline). Chosen: table (2), with pipelining after an LDR; the prose's load-then-store example (3 cycles, page 37) is reproduced by 2 + (2 - 1). Alternative: STR with immediate = 1 and no discount, also reproduces it.
2. **TBB/TBH.** Table: 2 + P (at most 5). Prose (page 37): two cycles for the load, one for the add and three for the pipeline reload, stated as a minimum of six. 2 + 1 + 3 = 6 = 3 + P with P = 3. Chosen: table (2 + P).
3. **LDM example arithmetic.** The prose (page 37) gives a three-register LDM as 2+1+1 and states the total as 5; 2+1+1 is 4. The table (1 + N = 4) and the eight-register store (9 = 1 + 8) agree with 4. Chosen: 1 + N.
4. **TEQ row** has no Cycles value and writes `<op1>` where the neighbouring rows write `<op2>`. Chosen: 1 cycle (assumed).
5. **"Pd" is not a defined symbol.** The abbreviations define P only; the "d" is footnote d (the conditional branch takes one cycle when not taken). Read as P with footnote d.
6. **N for LDRD/STRD** (rows "1 + N", operands "Rd, Rd") is defined as the number of registers in a register list; these rows have no list. Read as N = 2 (consistent with the prose).
7. **B has no range.** B is defined with a minimum only (DSB/DMB zero, ISB a pipeline refill), W has none at all. A `[[param]]` needs a maximum, so neither is a parameter.
8. **IT.** The table gives 1 (with footnote e); the footnote says an IT can be folded into the preceding 16-bit instruction and then costs nothing. Both readings are possible depending on the preceding instruction; the model charges 1 (table).
9. **Pipelining symmetry.** Footnote c says neighbouring single loads and stores can pipeline; the prose (page 37) says a store pipelines only after a load and nothing pipelines after a store. Chosen: the prose (LDR first, LDR or STR next).
10. **SVC and BKPT** have "-" as the cycle count (not "0").
11. **LDR PC minimum.** The prose (page 36) gives a minimum of five cycles (three of them for the reload); the table gives 2 + P; they agree only at P = 3.
12. **General versus specific pipelining statement.** The document says loads are pipelined when possible (page 37) but that base-update loads are not normally pipelined (page 36); the base-update load is an LDR, and the specific statement was preferred.

## Not modelled

Documented but not representable:

- Base-update load reducing to one cycle when the next instruction reads no register (`load_update` stays at 2).
- Early termination of SMULL/UMULL/SMLAL/UMLAL and of SDIV/UDIV (range parameters used; the data dependence is not modelled) and the interruptibility of the long multiplies.
- IT folding into zero cycles (footnote e).
- Unaligned halfword/word access penalties (+1, +2 cycles), which depend on the run-time address.
- Extra cycle for `LDR Rx,[PC,#imm]` caused by contention with the fetch unit.
- Store buffer behaviour (full or disabled buffer delaying the next instruction, stalled stores delaying a later load/store).
- Continue cost of 1 or 2 cycles when an interrupted LDM/STM resumes.
- W (waiting time of WFE/WFI) and B above its minimum (DSB/DMB/ISB).
- SVC and BKPT (no cycle count documented); exception entry/return costs are not in these pages.
- "More if stalled" effects of load/store/fetch wait states beyond the `mem` flag of the plugin.

Not described by the document: the cost of instructions not listed in Table 3-1 (for example `sub pc, ...`), and the exact conditions that decide the value of P (alignment, width, early speculation); P is only bounded.

## Coverage

- Executed on both images with the default cost: only `bkpt` (not costed by the document). `svc` and `udf` never appear in the images and would also take the default.
- Rules never executed on `trm_tests`/`bench_m3` (so only validated against assembled and disassembled probe instructions): `mov_pc`, `add_pc`, `ldr_pc`, `ldm_pc`, `tbb_tbh`, `cbz`, `ldrex`, `strex`, `cps`, `mrs`, `msr`, `wfe_wfi`, `isb`, `dmb_dsb`, `clrex`, `mlal`, `saturate`, `teq`, `rotate`, `clz`, `extend`, `reverse`, and on one image each `mul`, `ldm`, `stm`, `nop_sev`.
- Instructions with an IT condition suffix (`moveq`, `addne`, ...) fall to the default 1 for data-processing forms, which equals the documented 1 cycle. The load/store/branch/multiply/divide/multiple families carry an optional condition suffix in their regexes, so `ldrne`, `bxhi` or `popeq {pc}` are costed like their unconditional forms.
- Cost 1 data-processing mnemonics not listed in Table 3-1 (for example 32-bit variants with other mnemonics) also take the default 1; acceptable because the document states 1 cycle for every neighbouring data-processing row.
