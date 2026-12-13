# SIL Kit bridge: stock QEMU + any SystemC TLM model

This directory connects a normal QEMU (with `plugin/libcyclemodel.so`) to a
SystemC/TLM-2.0 model through [Vector SIL Kit](https://github.com/vectorgrp/sil-kit).
It is an **observe-only** bridge: the model sees every forwarded bus access and
reports its timing, but QEMU does not wait for it, so guest timing is unchanged.

```
+---------------------+        SIL Kit topics          +----------------------+
| QEMU                |   <prefix>/tx  (SilKitTx) -->  | SystemC participant  |
|  cyclemodel plugin  |                                |  SilKitScBridge      |
|  cycle counter ---- |   <prefix>/rx  (SilKitRx) <--  |   b_transport        |
+---------------------+                                |   any TLM target     |
                                                       +----------------------+
```

## Message format

`silkit/include/silkit_wire.h` defines two fixed-size records copied with
`memcpy` (native byte order; both participants run on the same host):

`SilKitTx` (plugin -> SystemC), 72 bytes:

| field | meaning |
|---|---|
| `seq` | transaction number, monotonic |
| `cycle` | guest cycle count at the access (after the wait-state charge) |
| `ns` | `cycle` converted with `hz` |
| `addr`, `size` | access address and size in bytes |
| `data` | store value (0 for loads) |
| `cost_cycles` | cycles the plugin charged for this access (data wait states) |
| `hz` | clock used for `ns` |
| `flags` | `SILKIT_TX_WRITE`, `SILKIT_TX_END` |

`SilKitRx` (SystemC -> plugin), 56 bytes:

| field | meaning |
|---|---|
| `seq` | echoed request |
| `qemu_cycle`, `qemu_ns` | echoed request timestamps |
| `sc_ns` | `sc_time_stamp()` after `b_transport` |
| `delay_ns` | delay annotated by the model |
| `data` | value read for loads |
| `status` | `SILKIT_RX_OK`, `SILKIT_RX_ERROR`, `SILKIT_RX_END` |

Topics are `<prefix>/tx` and `<prefix>/rx` with media type
`application/x-silkit-cyclemodel`; the default prefix is `cyclemodel`.

## Plugin side

Built by `scripts/build_plugin.sh` when `SILKIT_ROOT` is set (or a `silkit.pc`
exists). Options added to the plugin:

| option | meaning |
|---|---|
| `silkit=<name>` | join the registry as participant `<name>` |
| `silkit-uri=<uri>` | registry URI (default `silkit://localhost:8501`) |
| `silkit-topic=<prefix>` | topic prefix (default `cyclemodel`) |
| `silkit-log=<file>` | write every published record as JSONL |
| `io=<base>:<size>` | forward accesses in this range (repeatable) |

Without `io=`, real MMIO accesses (`qemu_plugin_hwaddr_is_io`) are forwarded.
At exit the plugin publishes an `END` record and waits for its response, which
drains in-flight transactions before the participant shuts down.

## SystemC side

`SilKitScBridge` is a SystemC module with a `simple_initiator_socket`; bind it to
any TLM target that implements `b_transport`:

```cpp
DemoMemory model("model");
cyclemodel::SilKitScBridge bridge("bridge", config);
bridge.socket.bind(model.socket);
```

The demo (`src/demo_sc_main.cpp`) binds a `DemoMemory` with configurable latency.
Replace it with your own module and keep the `bind` line.

The SIL Kit callback runs on the communication thread; it pushes records into an
`sc_prim_channel` queue and uses `async_request_update()` to wake the SystemC
thread. The SystemC thread processes one transaction at a time, so `sc_time`
advances by the model's annotated delay.

## Build and run

```bash
export SILKIT_ROOT=/opt/SilKit        # include/silkit/... and lib/libsilkit.so
SILKIT_ROOT=$SILKIT_ROOT bash scripts/build_plugin.sh
cmake -S silkit -B silkit/build && cmake --build silkit/build
bash silkit/run_demo.sh
```

`run_demo.sh` starts `sil-kit-registry`, the SystemC demo and QEMU with
`fw/silkit_demo.elf`, then compares the logs. Useful environment variables:
`BASE`, `SIZE`, `WAIT_CYCLES` (plugin charge per access), `LATENCY_NS` (model
delay), `HZ`, `MODEL`, `SILKIT_URI`, `RUN_DIR`.

`run_comparison.sh` runs the same firmware twice through the same bridge and
peripheral: once with `models/flat.toml` (one cycle per instruction, no wait
states, the icount-like baseline) and once with `models/picorv32.toml` plus one
wait-state cycle per access.

| Metric | Flat 1-cycle | PicoRV32 datasheet |
|---|---:|---:|
| total guest cycles | 251 | 1009 |
| total guest time | 2.510 us | 10.090 us |
| first / last access | 180 / 2350 ns | 660 / 9520 ns |
| access window | 2170 ns | 8860 ns |
| plugin vs model | -480 ns | 0 ns (48/48) |

Without instruction-level costs QEMU makes the guest 4.02x faster and compresses
the peripheral access window by 4.08x; it also charges nothing for the bus
accesses, while the datasheet model matches the model's annotated delay exactly.

## What is compared

For every transaction the SystemC log contains the plugin's `cost_cycles`/`hz`
and the model's `delay_ns`. `scripts/compare_silkit_timing.py` reports

* per transaction: plugin nanoseconds versus model nanoseconds and the error;
* totals and the maximum absolute error;
* with `--plugin`, transactions forwarded by QEMU but not seen by SystemC.

This compares the *access charge* the plugin applies against the *latency the
model annotates*. It does not compare absolute guest time to model time,
because the two clocks are not coupled.

## Limitations and next step

* Observe-only: the model's delay does not feed back into guest time.
* One participant per QEMU process; SIL Kit virtual-time sync is not used.
* A transaction is available to the model only after QEMU produced it; reads do
  not affect the guest.

Closed-loop coupling means letting the model's `delay_ns` extend the plugin's
cycle count and blocking the vCPU until the response arrives. The next step is
to make `SilKitRx.delay_ns` feed `add_cycles()` and to use SIL Kit's async step
handler so the vCPU can wait without deadlocking the communication thread.

## Licensing

The SystemC bridge, demo and scripts under `silkit/` are Apache-2.0. The plugin
and `plugin/silkit_bridge.*` are GPL-2.0-or-later (they are loaded into QEMU).
SIL Kit (MIT) and SystemC (Apache-2.0) are not distributed.