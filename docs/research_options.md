# Timing-accurate microcontroller model connected to SystemC peripherals via SIL Kit

Research date: 2026-12-12. Context: Loosely-Timed (LT) SystemC/TLM-2.0 peripheral models (I2C/SPI chips) already exist. The next step is to add the MCU itself, running real firmware, with better timing than stock QEMU, and to link it to those peripherals through Vector SIL Kit.

Facts come from primary sources (links inline). Items marked **[UNVERIFIED]** could not be confirmed. Items marked **[PROPOSAL]** are my own design suggestions, not published results.

---

## 1. Why stock QEMU is not enough

- QEMU's `icount` is an instruction counter, not a cycle model. The docs say so: it "should not be confused with cycle accurate emulation - QEMU does not attempt to emulate how long an instruction would take on real hardware" ([tcg-icount.rst](https://qemu.readthedocs.io/en/master/devel/tcg-icount.html)).
- `-icount shift=N` means one instruction takes 2^N ns of virtual time, with no per-opcode cost, flash wait states, bus arbitration or pipeline. `sleep=off` gives deterministic timing, but cannot be combined with `shift=auto` or `align=on`. icount is incompatible with multi-threaded TCG.
- MMIO is instruction-granular: an I/O access forces a one-instruction translation block with an exact icount.
- QEMU does cover the cores: `mps2-an385` (M3), `an386` (M4), `an500` (M7), `an505`/`an521` (M33), `mps3-an547` (M55), plus STM32/nRF boards and RISC-V.

## 2. What SIL Kit offers (verified in the docs and repo)

- [vectorgrp/sil-kit](https://github.com/vectorgrp/sil-kit): MIT, v5.0.8 (2026-10-14), actively maintained.
- Services: CAN, Ethernet, FlexRay, LIN, pub/sub, RPC, lifecycle/time sync, logging. **There is no I2C or SPI service.**
- Virtual time ([docs](https://vectorgrp.github.io/sil-kit-docs/simulation/simulation.html)):
  - Each participant gets `SimulationStepHandler(now, duration)` and must simulate `[now, now+duration)`. `duration` is chosen per participant; the unit is `std::chrono::nanoseconds`.
  - Time is distributed without a central instance; progress is limited by the slowest participant.
  - Messages sent during a step are mapped to the step's start time. **Users cannot set message timestamps.**
  - The blocking handler delivers outgoing messages only after the handler returns. The **async handler** (`SetSimulationStepHandlerAsync` + `CompleteSimulationStep()`) allows messages in and out during a step, and explicitly supports two-way communication (e.g. RPC) inside a step.
  - Messages sent outside a step (e.g. in a reception handler) can arrive with timestamps older than the receiver's current time.
  - Pub/sub messages are delivered "without any modelled latency".
- Existing [sil-kit-adapters-qemu](https://github.com/vectorgrp/sil-kit-adapters-qemu) (MIT): bridges QEMU **Ethernet and chardev** (socket backend) to SIL Kit pub/sub. It is not time-synchronised: it just forwards bytes between sockets and topics, so it is not a basis for timing-accurate I2C/SPI.

### Consequences for the design

1. SIL Kit gives a coarse, step-based virtual-time barrier, not a fine-grained event kernel. Bit-level I2C/SPI waveforms across SIL Kit would need a step of one bit period, which is far too slow.
2. The sensible abstraction is a transaction-level one: **one SIL Kit message = one bus transaction (I2C frame or SPI chip-select frame)**.
3. A peripheral's response to a read must come back within the same transaction. Pub/sub alone adds at least one step of latency. Use the async step handler with RPC, or a request/response protocol with explicit delay (section 5).

---

## 3. Existing alternatives

### 3.1 Summary table

| Option | Timing fidelity | SystemC/TLM or external interface | Cores | Licence / cost | How to sync with SIL Kit |
|---|---|---|---|---|---|
| QEMU stock + `-icount` | Instruction count, fixed ns/insn | qtest socket, TCG plugins | M3/M4/M7/M33/M55, RISC-V | GPL-2.0 | qtest `clock_step`/`clock_set`, or plugin `qemu_plugin_update_ns` |
| QEMU + `contrib/plugins/ips.c` | Constant IPS, no per-opcode cycles | Plugin API | Any TCG target | GPL-2.0 | Plugin controls virtual time |
| **Qbox** (Qualcomm) | Instruction-count approximate | Native TLM-2.0 initiator | M7, M55, A/R-class, RISC-V, Hexagon | BSD-3 (Qbox) + GPL (QEMU fork) | SystemC kernel inside a SIL Kit participant |
| **Renode** (Antmicro) | Instruction-based, MIPS-scaled, deterministic | TCP/native `renode_bridge` to SystemC, Verilator/DPI | Cortex-A/R/M, RISC-V | MIT | `renode_run_for` via ExternalControl: SIL Kit is the time master |
| Arm FVP / Fast Models | Functionally accurate, not cycle accurate | SystemC interfaces (Fast Models) | M55/M85 (Corstone) | Ecosystem FVPs free; Fast Models commercial | **[UNVERIFIED]** |
| Arm Cycle Models / DesignStart Eval | Cycle accurate | SystemC wrapper (recollection) **[UNVERIFIED]** | M0, M3 | Free eval EULA, commercial beyond | Clock per step, once wrapped |
| Verilator + RTL core | **Cycle accurate** | `--sc` SC_MODULE or C++ wrapper | RV32 (Ibex, CV32E40P, VeeR, VexRiscv); M0/M3 DesignStart | LGPL/Artistic (Verilator); Apache/Solderpad/MIT cores | Toggle the clock for `duration / period` cycles per step |
| riscv-vp / riscv-vp++ | Instruction-based + TLM delays | Native SystemC (LT) | RV32/64 | MIT | `sc_start(duration)` per step |
| gem5 | Cycle-approximate | SystemC kernel + TLM bridge in tree | A-class Arm only (no M-profile found) | BSD-3 | Not evaluated; poor fit |
| simavr / avr8js / rp2040js | Instruction/cycle level, single MCU | Library API | AVR / RP2040 | GPL-3 / MIT / MIT | Step API |

### 3.2 QEMU time-control mechanisms

- **TCG plugin time control** ([qemu-plugin.h](https://github.com/qemu/qemu/blob/master/include/plugins/qemu-plugin.h)): `qemu_plugin_request_time_control()` and `qemu_plugin_update_ns(handle, time_ns)`. Only one plugin can hold time control; time only moves forward; no effect in user mode.
- **`contrib/plugins/ips.c`** (Linaro, commit 72db6d54a4, 2024-06): constant instructions-per-second model with `ips=` and `ipq=` options. It counts instructions per TB, sleeps if the vCPU is ahead of wall-clock, and calls `qemu_plugin_update_ns()`. There is **no per-opcode cycle table**; I found no public plugin that has one.
- **qtest** (`system/qtest.c`): "The qtest client is completely in charge of the QEMU_CLOCK_VIRTUAL", with `clock_step`, `clock_step NS`, `clock_set NS`. This is an external-stepping interface, but it is a test protocol; I did not verify it with full firmware plus devices.
- **QEMU Clock API** models peripheral clock trees (`clock_set_hz`...), not CPU cycles.

### 3.3 Qbox ([qualcomm/qbox](https://github.com/qualcomm/qbox))

- BSD-3, v7.4.5 (2026-11-25), active. Uses a QEMU fork (`qualcomm/qemu`, pinned `libqemu-v11.0-v0.22`). The README notes GitHub Actions is disabled, so the build recipe is not CI-verified.
- QEMU is wrapped as a SystemC TLM-2.0 initiator; needs C++17 and SystemC >= 2.3.1a. CPUs include **Cortex-M7 and Cortex-M55**, Cortex-A/R, RISC-V, Hexagon. `platforms/cortex-m55-remote` runs an M55 in a separate process through a remote TLM interface.
- Time coupling: `tcg_mode` = `COROUTINE` (single-threaded, deterministic with icount), `SINGLE`, `MULTI` (default). `sync_policy` includes `tlm2` (COROUTINE only), `multithread-quantum` (default), `multithread-rolling/adaptive/unconstrained/freerunning`. `time_sync_strategy` is `quantum_keeper` or `mcips`.
- **MCIPS** is a SystemC module that registers TCG plugin callbacks, counts instructions per vCPU and converts them to `sc_time` using a per-CPU instructions-per-second value (requires `accel=tcg` and `tcg_mode=MULTI`).
- Net result: QEMU time is tied to `sc_time` by **instruction count**. It integrates well with SystemC, but it is not cycle accurate.

### 3.4 Renode ([renode/renode](https://github.com/renode/renode))

- MIT, v1.17.1 (2026-11-23), active. Cores: Arm Cortex-A/R/M, RISC-V.
- Deterministic virtual time with 1 ns resolution ([time framework](https://renode.readthedocs.io/en/latest/advanced/time_framework.html)). CPU speed is a per-CPU `PerformanceInMips` (default 100), so it is instruction-based. I found no pipeline/wait-state model, and no explicit "not cycle accurate" quote **[UNVERIFIED as a quote]**.
- **External time stepping exists:** `emulation CreateExternalControlServer "<NAME>" <PORT>`, with a C client (`renode_connect`, `renode_run_for`, `renode_get_current_time`, ...). `renode_run_for` fits directly into a SIL Kit step handler. I did not check whether it accepts units finer than microseconds.
- SystemC: [antmicro/renode-systemc-examples](https://github.com/antmicro/renode-systemc-examples) (Apache-2.0). Separate-process architecture, `SystemCPeripheral` over TCP to a `renode_bridge` module with standard TLM sockets; interrupts/GPIO, DMA, non-blocking TLM, a `timesync` example (STM32F401) and a `transaction-delay` example that honours the `b_transport` delay; in-process native bridge variant. Renode appears to be the time master here (I did not read the bridge source to confirm). Verilator/DPI paths exist ([renode-verilator-integration](https://github.com/antmicro/renode-verilator-integration), [renode-dpi-examples](https://github.com/antmicro/renode-dpi-examples)).

### 3.5 Arm Fast Models / FVPs / Cycle Models

- Fast Models are "functionally accurate programmer's view models" with SystemC interfaces ([Arm](https://www.arm.com/products/development-tools/simulation/fast-models)); commercial. FVPs are functionally accurate; free "Ecosystem FVPs" exist ([download](https://developer.arm.com/downloads/-/arm-ecosystem-fvps), JS-gated so the EULA was not read).
- **[UNVERIFIED]:** whether Corstone-300/310 FVPs expose SystemC/TLM sockets, per-instruction timing, or time stepping.
- Cycle Models: the product page now redirects to "Arm IP Explorer"; Cycle Model Studio availability is **[UNVERIFIED]**. The [DesignStart Eval](https://www.arm.com/resources/free-evaluation-arm-cpus) page still advertises a Cortex-M3 cycle model and obfuscated Cortex-M0/M3 RTL under a click-through EULA. Commercial use beyond evaluation needs an Arm licence.

### 3.6 RTL cores with Verilator (cycle accurate)

- Verilator v5.054 (2026-11-01), `LGPL-3.0-only OR Artistic-2.0`. `--sc` still generates an `SC_MODULE`, with continuing SystemC fixes in the changelog. `--timing` support and real-world speeds (my expectation: hundreds of kHz to a few MHz) are **[UNVERIFIED]**.

| Core | Licence | Status |
|---|---|---|
| lowRISC Ibex | Apache-2.0 | active |
| OpenHW CV32E40P | Solderpad 0.51 | push 2026-11 |
| OpenHW CV32E40X | Solderpad 0.51 (assumed) | stale (2024-11) |
| PicoRV32 | ISC | **archived** |
| VexRiscv | MIT | active |
| Cores-VeeR-EL2 | Apache-2.0 | active |

- RISC-V cores are RV32 only, so firmware must be built for RISC-V rather than Cortex-M. Obfuscated DesignStart RTL may not be accepted by Verilator **[UNVERIFIED]**.

### 3.7 SystemC-native VPs and others

- [riscv-vp](https://github.com/agra-uni-bremen/riscv-vp) (MIT): SystemC TLM-2.0, RV32GC/RV64GC, "instruction-based timing model + annotated TLM 2.0 transaction delays". [riscv-vp++](https://github.com/ics-jku/riscv-vp-plusplus) (MIT) extends it.
- Imperas riscvOVPsim: free binary, repo last pushed 2023; current commercial status **[UNVERIFIED]**.
- gem5 (BSD-3): has a SystemC kernel and TLM bridge, but no M-profile CPU found, so a poor fit.
- simavr, avr8js, rp2040js: single-MCU emulators; Unicorn and Zephyr `native_sim` have no usable CPU timing. Simics, Synopsys Virtualizer, Cadence, Corellium, SoCRocket, MAME, Qiling were **not investigated**.

### 3.8 Related research

Titles/venues verified via Crossref/arXiv; findings are inferred from titles unless noted.

| Ref | Paper |
|---|---|
| 1 | Chiang, Yeh, Tseng, "A QEMU and SystemC-Based Cycle-Accurate ISS for Performance Estimation on SoC Development", IEEE TCAD 2011, doi:10.1109/tcad.2010.2095631 |
| 2 | Yeh, Tseng, "A fast cycle-accurate instruction set simulator based on QEMU and SystemC for SoC development", IEEE MELECON 2010, doi:10.1109/melcon.2010.5475901 |
| 3 | Schreiner, Görgen, Grüttner, Nebel, "A quasi-cycle accurate timing model for binary translation based instruction set simulators", IEEE SAMOS 2016, doi:10.1109/samos.2016.7818371 |
| 4 | Böhm, Franke, Topham, "Cycle-accurate performance modelling in an ultra-fast just-in-time dynamic binary translation instruction set simulator", IEEE SAMOS 2010, doi:10.1109/icsamos.2010.5642102 |
| 5 | Bauer, Freiling, "Towards Cycle-Accurate Emulation of Cortex-M Code to Detect Timing Side Channels", IEEE ARES 2016, doi:10.1109/ares.2016.94 (QEMU-based or not: unverified) |
| 6 | Guo, Mullins, "Accelerate Cycle-Level Full-System Simulation of Multi-Core RISC-V Systems with Binary Translation", arXiv 2005.11357 (abstract verified: >20 MIPS cycle-level, ~100x faster than detailed simulators, switchable functional/timing modes) |
| 7 | Cucchetto et al., "A common architecture for co-simulation of SystemC models in QEMU and OVP virtual platforms", IEEE VLSI-SoC 2014, doi:10.1109/vlsi-soc.2014.7004154 |
| 8 | Jünger, Weinstock, "Scalable Software Testing in Fast Virtual Platforms: Leveraging SystemC, QEMU and Containerization", arXiv 2506.10624 (abstract verified; about test scaling, not timing) |

Not found: any paper on `qemu_plugin_update_ns`-based time control; the Qbox/libqbox ERTS 2016 paper is recalled only.

---

## 4. New options **[PROPOSAL]**

These are design suggestions that follow from the verified building blocks above; none has been built or measured.

### Option A: QEMU with a cycle-table TCG plugin (cycle-approximate, stays on QEMU)

- Write a plugin that, for each executed instruction (or each TB, with a precomputed cost), adds an **opcode-class cycle cost** for the target core (e.g. Cortex-M3/M4 or Ibex tables), and advances guest time with `qemu_plugin_update_ns()`. This replaces the constant-IPS model of `ips.c`.
- Add penalties that icount cannot see: flash wait states by address range, load/store bus penalties, taken-branch penalty, and a cost for each MMIO access (from the TLM delay of the peripheral).
- Pros: keeps QEMU's speed and board/firmware compatibility. Cons: still approximate (no real pipeline/bus contention); needs per-core tables and validation; per-instruction plugin callbacks reduce speed; the plugin and `-icount` interplay must be checked.

### Option B: Calibrate Option A against an RTL golden reference (most publishable)

- Run the same firmware on a **Verilator-simulated RTL core** (Ibex first; Cortex-M3 DesignStart if the licence and Verilator allow) and on QEMU + plugin. Fit the per-opcode/penalty table to RTL cycle counts, then **report the residual timing error** per workload.
- An independent reference replaces a trusted model, so the residual timing error can be quantified directly.
- Consequence: the first target core should be a RISC-V core with open RTL (Ibex), since open Cortex-M RTL is not available.

### Option C: Switchable fidelity (fast QEMU, RTL on demand)

- Run firmware in QEMU/Qbox and hand over to a Verilator RTL core for timing-critical windows (e.g. around an I2C/SPI driver call), as in the functional/timing mode switch of Guo & Mullins (ref 6). State transfer (registers, memory) is the hard part; treat as research.

### Option D: Renode as the MCU, SIL Kit as time master

- A thin SIL Kit participant owns the step handler and calls `renode_run_for(duration)` through the ExternalControl API. Peripheral accesses leave Renode via a custom peripheral (or `renode_bridge`) and become SIL Kit messages (section 5).
- Pros: deterministic, Cortex-M support out of the box, time stepping already exists. Cons: timing is still instruction/MIPS based, so it does not beat Qbox in fidelity; the SystemC bridge assumes Renode is the master, so SIL Kit would replace the SystemC kernel as time source.

### Option E: Native SystemC ISS (riscv-vp++) as the MCU

- Instruction-based timing with annotated TLM delays is already the LT style of the peripheral models. A SIL Kit participant wraps `sc_start(duration)`. Pros: no process or time-bridge glue between MCU and peripherals if they share a SystemC kernel. Cons: RISC-V only; fidelity is the same class as QEMU + table.

### Option F: Verilator RTL MCU as a SIL Kit participant (highest fidelity)

- Wrap the Verilated core as a participant. Per step, toggle `clk` for `duration / clock_period` cycles; the core's bus master is translated to one SIL Kit transaction message per access. Gives true cycle accuracy at kHz-to-MHz speed, which is enough for I2C/SPI driver-level tests and for generating the Option B reference.

### Recommendation

1. **Reference first:** Option F with Ibex to obtain a cycle-accurate baseline (also the calibration source for Option B).
2. **Practical platform:** Option A/B (QEMU, possibly via Qbox in `COROUTINE` + `tlm2` + icount mode for determinism) with the calibrated cycle-table plugin, as it keeps the firmware ecosystem and speed.
3. **Fallback with the least work:** Option D (Renode + ExternalControl), if Cortex-M firmware matters more than timing precision.

---

## 5. Connecting the MCU to the LT peripherals through SIL Kit **[PROPOSAL]**

> **Implemented (observe-only):** `silkit/` contains a first version of this design. The plugin publishes one message per bus transaction and a SystemC participant calls `b_transport` on any TLM target; both timings are compared offline. Steps 3-7 below (delay feedback into guest time, async step handling, determinism checks) are not implemented yet.

```
 +-----------------+      SIL Kit participant       +----------------------------+
 | MCU participant |  --- bus-transaction request -> | Peripheral participant     |
 | (QEMU / Renode  |                                 | (existing LT SystemC       |
 |  / Verilator)   |  <-- response + delay ns ------ |  model behind a TLM shim)  |
 +-----------------+                                 +----------------------------+
        ^  step handler: run MCU for `duration`                ^ step handler: sc_start(duration)
        +------------------ SIL Kit virtual-time sync ---------+
```

1. **Transport:** since SIL Kit has no I2C/SPI service, model each bus transaction as a message (pub/sub for fire-and-forget writes, RPC for reads). A suitable message layout is: I2C = 7-bit address + written bytes + read length; SPI = one chip-select-low frame; response = status (ACK/NACK or TLM address error) + data + `delay_ns`.
2. **Peripheral side:** a shim turns each request into a TLM `b_transport` call on the existing model and returns the payload plus the **annotated delay** (the `sc_time` the LT model adds). The peripheral models need no change.
3. **Timing of the response:** SIL Kit cannot attach a user timestamp to a message, so carry the delay **inside the payload**. The MCU participant adds `delay_ns` (plus bus transfer time derived from the bus clock) to its own virtual time when it resumes. This puts the timing in the data rather than in SIL Kit's transport.
4. **Step size:** choose the step as the smallest latency that must be resolved (e.g. 1-10 us). Smaller steps raise accuracy and lower speed, because the slowest participant bounds progress. Within a step the MCU may run ahead only to the step end.
5. **Handlers:** use `SetSimulationStepHandlerAsync` so that the MCU thread can issue an RPC and wait for the answer inside a step, as the docs allow. The blocking handler would delay outgoing messages until the handler returns, which breaks synchronous reads.
6. **Interrupts/GPIO:** peripheral-to-MCU events (e.g. ADS1115 ALERT, TCA9555 INT) as pub/sub messages stamped by SIL Kit at the sender's step start. Their latency is therefore quantised to the step size.
7. **Determinism check:** SIL Kit documents that a message with timestamp T may arrive before or after the step for T. Therefore avoid depending on same-timestamp ordering, and validate repeatability across runs.

### Open risks

- Quantisation: bit-level bus timing (clock stretching, I2C arbitration) is not representable; only frame-level timing is.
- Cost of one RPC per bus transaction may dominate runtime; measure it against the throughput of the peripheral models themselves (millions of TLM transactions per second are typical for LT SystemC models).
- QEMU's qtest and plugin time-control paths were not verified together with full firmware plus devices.

---

## 6. Gaps in this research

- Arm FVP/Fast Models (SystemC export, Ecosystem FVP EULA, time control) and Cycle Model Studio availability: pages were JS-gated.
- Renode SystemC time-sync direction and sub-microsecond `run_for` units: not confirmed from source.
- Verilator `--timing` status and measured simulation speeds: not confirmed.
- No existing per-opcode cycle-table QEMU plugin found; related work is mostly assessed from titles (abstracts read for refs 6 and 8 only).
- Simics, Synopsys Virtualizer, Cadence, Corellium, SoCRocket, MAME, Qiling: not investigated.
