# Licensing

This repository combines files under two licenses. Each file carries an `SPDX-License-Identifier` header naming its license; the full texts are in [`LICENSES/`](LICENSES/).

| Files | License | Why |
|---|---|---|
| `plugin/cyclemodel.c`, `plugin/silkit_bridge.{h,cpp}` | **GPL-2.0-or-later** ([`LICENSES/GPL-2.0-or-later.txt`](LICENSES/GPL-2.0-or-later.txt)) | The plugin is compiled against QEMU's plugin API (`qemu-plugin.h`, GPL-2.0-or-later) and loaded into the QEMU process; its option parsing and time-control pattern follow QEMU's `contrib/plugins/ips.c` (Linaro, GPL-2.0-or-later). The SIL Kit bridge is part of the same shared object. |
| `ibex_sim/ibex_wrap.sv` | **Apache-2.0**, copyright lowRISC contributors | Adapted from `examples/simple_system/rtl/ibex_simple_system.sv` of the Ibex project; see [`NOTICE`](NOTICE). |
| all other source files, scripts, firmware, timing descriptions, harnesses (`fw/`, `fw_m3/`, `rtl/`, `ibex_sim/`, `models/`, `scripts/`, `verification/`, `silkit/`) | **Apache-2.0** ([`LICENSES/Apache-2.0.txt`](LICENSES/Apache-2.0.txt)) | Own work; copyright jrvrc. |
| documentation (`README.md`, `agents.md`, `docs/`, `datasheets/README.md`, `models/extracted/cortex_m3_report.md`) | **Apache-2.0** | Same as the code they document. |

Using the plugin does not make your firmware, your timing descriptions or your SystemC/SIL Kit models GPL: the plugin only reads a text file and observes the guest through QEMU. Distributing the plugin binary together with a QEMU build is subject to the GPL (source offer) as for any QEMU plugin.

## What is not in this repository

Third-party material is **fetched by `scripts/setup.sh` or installed by the user, not distributed**, and keeps its own license:

| Component | License | Used for |
|---|---|---|
| QEMU 11.1.4 | GPL-2.0 (with parts under other licenses, see QEMU's `COPYING`) | emulator |
| Capstone 5.0.3 | BSD-style (its `LICENSE.TXT`) | Arm disassembly for QEMU |
| PicoRV32 | ISC | RTL for validation |
| Ibex | Apache-2.0 | RTL for validation |
| FuseSoC | BSD-2-Clause | resolving Ibex's file list |
| SIL Kit | MIT | transport between QEMU and SystemC |
| SystemC | Apache-2.0 | SystemC kernel for the TLM model |

The Arm Cortex-M3 Technical Reference Manual (DDI0337H) is Arm's copyright and is **not** included. Timing descriptions refer to it by page and by hashed page references (see the README, section *Sources: page references instead of quotations*), and the manual's own text appears nowhere in the repository except where a fact (a cycle count, an instruction sequence) is stated in our own words.

## Before publishing

- If the work was done as part of employment or a research project, check who holds the rights.
- This file describes the intended licensing; it is not legal advice.
