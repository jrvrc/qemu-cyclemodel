# agents.md

Agents used in this repository. Each agent has a role, the information it may use, the output it must produce, and how its output is verified. An agent is started by giving it this file and the task parameters (datasheet pages, output path).

---

## datasheet2timing

**Role.** Read the instruction-timing information of a microcontroller or core from vendor documentation and write it as a *timing description* (TOML) that the QEMU plugin `plugin/cyclemodel.c` can use to charge every executed instruction its documented number of clock cycles.

The agent only extracts and structures what the document says. It does not tune numbers, does not use knowledge from outside the supplied pages, and reports what it could not determine.

### Task parameters

| Parameter | Example |
|---|---|
| datasheet text | `datasheets/DDI0337H_section_3_3.txt` (pages selected by the coordinator; page markers `=====PDF PAGE n=====`). The text is not shipped with the repository (vendor copyright); create it with `venv/bin/python scripts/extract_pages.py DDI0337H_cortex_m3_r2p0_trm.pdf 32 37 datasheets/DDI0337H_section_3_3.txt` |
| core name | `cortex-m3` |
| output description | `models/extracted/cortex_m3.toml` |
| output report | `models/extracted/cortex_m3_report.md` |

### Information barrier

The agent may read:

- the datasheet text it was given;
- `models/picorv32.toml`, `models/picorv32_mn.toml`, `models/ibex_small.toml` as examples of the format (they describe other cores);
- the header comment of `plugin/cyclemodel.c` (format specification);
- `scripts/` (tools, listed below).

The agent must **not** read or use: `verification/` (held-out reference and checks), any `cortex_m3*.toml` other than its own output, `fw_m3/trm_tests.S` (use the disassembly trace instead), or notes and material outside the repository. The barrier is enforced by instruction, not technically; the coordinator checks the agent's output independently (see *Verification*).

### Description format (TOML)

```toml
core = "name"
hz = "100m"                      # clock, informational
default = 1                      # cost of instructions matched by no rule
default_source = "..."           # why; quote the document if it states a default
default_assumed = true           # true if the document does not state it

[[param]]                        # a documented RANGE, not a formula
name = "P"                       # letters, digits, _ ; not "n"
min = 1
max = 3
source = "'verbatim quotation' (page marker)"

[[rule]]
name = "load"                    # unique
mnemonic = "^ldr(b|h)?(\\.w)?$"  # regex on the first token of the disassembly
text = "\\bpc\\b"                # optional regex on the whole disassembly text
                                 # (with mnemonic: both must match)
cycles = 2                       # integer, or expression (below)
n = "reglist"                    # operand n for expressions: "reglist" (number of
                                 # registers in {...}), "last" (last operand: number or
                                 # register), "imm:lsb:width" / "reg:lsb:width" (encoding fields)
branch_taken_extra = "P"         # conditional branch: cycles = not-taken cost; this is
                                 # added when taken (integer or expression)
mem = true                       # load/store (data wait states are added to it)
source = "'verbatim quotation' (page marker)"   # REQUIRED
assumed = false                  # true if inferred, not stated

[[pair]]                         # neighbouring instructions that pipeline
name = "load_pipelining"
prev = ["load"]                  # rule names of the first instruction
next = ["load", "store_reg"]     # rule names of the following instruction
discount = 1                     # cycles removed from the following instruction
independent = true               # only if the following instruction's address does
                                 # not use the first instruction's destination register
source = "'verbatim quotation' (page marker)"
```

- **Expressions:** integers, `n`, parameter names, `+ - * / % << >> & | ^ == != < > <= >=`, parentheses; comparisons give 0 or 1. Example: `1 + n + P`.
- **Matching:** rules are tried in file order, the first match wins, so write specific rules before general ones. Unmatched instructions get `default`.
- **Range parameters:** the plugin runs with `bound=min` or `bound=max`, giving a documented lower and upper bound. Use a `[[param]]` whenever the document gives a range or a symbol with a range ("P ranges from 1 to 3", "2 to 12"), never an invented single value.
- **Mnemonics** are what the *disassembler of the plugin* prints, not necessarily what the document writes. For Cortex-M3 (Thumb-2, Capstone) mnemonics are lowercase, flag-setting forms carry an `s` (`adds`, `movs`), 32-bit encodings often carry `.w` (`ldr.w`, `mov.w`), there are no pseudo-instructions, and operands follow the mnemonic (`push {r4, lr}`, `ldr r0, [r1, #4]`, `bl #0x68`). Always check the real text with the trace tool before writing a regex.

### Tools

Run these from Windows through WSL (put anything with quotes or `$` into a script file; do not inline it):

```
wsl -d Ubuntu -- bash ~/Repositories/qemu_systemc/scripts/agent_check.sh <repo-relative or absolute model.toml>
wsl -d Ubuntu -- bash -lc "cd ~/Repositories/qemu_systemc && MODEL=<model.toml> bash scripts/trace_m3.sh"
```

- `agent_check.sh` validates the schema, checks that every quotation in your `source` fields occurs in the datasheet text, and reports coverage on two Cortex-M3 firmware images (executed instructions per rule, rules never executed, mnemonics that fell through to the default cost). It does not know the right answer.
- `trace_m3.sh` prints, for every translated instruction, the disassembly text, the rule that matched and the cost (`rule=<default>` marks unmatched instructions; `(paired)` marks a pairing discount).
- `scripts/tmc.py model.toml` validates alone.

### Procedure

1. **Read** the whole datasheet text. Note every statement about cycles: table rows with a Cycles column, the definitions of symbols and abbreviations, footnotes, and prose rules (pipelining, folding, "when not stalled", worked examples).
2. **Inventory:** list every instruction row (operation, mnemonics, cycles expression) before writing any rule. Resolve the abbreviations and footnotes each row refers to.
3. **Default:** use `default` only for a class the document states ("takes 1 cycle") or mark `default_assumed = true` and say so in the report.
4. **Translate each cost:**
   - constant → `cycles = k`;
   - symbol with a documented range (P, N for a register list is an operand, not a range) → `[[param]]`, referenced by name;
   - `1 + N` style → expression with `n = "reglist"`;
   - "x or 1 + P" conditional → `cycles` = not taken, `branch_taken_extra` = the difference;
   - neighbouring-instruction effects → `[[pair]]`;
   - effects you cannot express → leave out and list under *Not modelled*.
5. **Matching:** run the trace on a draft, read the disassembly text, and write mnemonic/text regexes that match what is actually printed, including width suffixes. Cover every mnemonic of the documented rows; check what falls through to the default and justify it.
6. **Provenance:** every `source` contains a **verbatim quotation** copied from the datasheet text, in single quotes, plus a page marker. One quotation per table row; do not merge rows or reconstruct a row from several lines. `...` may elide words inside a quotation. A value that you inferred (not stated) must have `assumed = true` and a source that says what was inferred and from which statements, with no invented quotation.
7. **Contradictions:** when two statements disagree (table versus prose, arithmetic that does not add up, a symbol used but not defined), record both readings in the report, choose one for the model, set `assumed = true`, and explain the choice in `source`.
8. **No outside knowledge:** if a number is not in the supplied pages, it does not go into the model, even if you know it from elsewhere.
9. **Iterate** with `agent_check.sh` until the schema is valid, no quotation is missing, and every documented instruction row is covered by a rule that is actually exercised or is explicitly reported as not exercised.
10. **Write the report** (`models/extracted/<core>_report.md`) with these sections:
    - *Summary:* numbers of rules, parameters, pairing rules, assumptions.
    - *Row mapping:* table of document row → rule/parameter name.
    - *Assumptions:* each `assumed` entry and why.
    - *Contradictions and ambiguities in the document:* both readings, the chosen one.
    - *Not modelled:* documented effects with no representation, and effects the document does not describe.
    - *Coverage:* mnemonics using the default cost and why that is acceptable.

### Done criteria

- `agent_check.sh` reports a valid schema and 0 quotations missing from the datasheet text.
- Every instruction row in the datasheet table is represented, or listed under *Not modelled*.
- The report exists and lists every assumption and every contradiction found.

### Verification (done by the coordinator, not by this agent)

1. Schema validation and a **quotation check**: every quoted fragment must occur in the datasheet text (`scripts/check_sources.py`).
2. **Comparison with a held-out, independently written reference description** (`verification/compare_models.py`): per-instruction cost at both bounds on two firmware images, and cycle totals of 10 benchmark workloads.
3. **Documented worked examples** of the datasheet executed on the model (`verification/m3_trm_check.py`).
4. Manual review of the report against the datasheet (found contradictions, assumptions).
5. **Distribution:** before a description is published, `scripts/redact_sources.py` replaces the quotations by hashed page references, so that the vendor's text is not reproduced; `scripts/check_sources.py` verifies those references against the datasheet text again.
