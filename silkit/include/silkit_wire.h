/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 *
 * Fixed-size wire records exchanged between the QEMU cyclemodel plugin and a
 * SIL Kit SystemC participant. Only fixed-width integers are used so that both
 * sides can memcpy the struct without any serialisation library.
 */
#ifndef SILKIT_WIRE_H
#define SILKIT_WIRE_H

#include <stdint.h>

#define SILKIT_WIRE_VERSION 1u

/* topic suffixes below the configured prefix */
#define SILKIT_TOPIC_TX "tx"
#define SILKIT_TOPIC_RX "rx"
#define SILKIT_MEDIA_TYPE "application/x-silkit-cyclemodel"

/* flags in SilKitTx.flags */
#define SILKIT_TX_WRITE 0x1u
#define SILKIT_TX_END 0x2u

/* status in SilKitRx.status */
#define SILKIT_RX_OK 0u
#define SILKIT_RX_ERROR 0x1u
#define SILKIT_RX_END 0x2u

/*
 * Request: one guest bus transaction, stamped with the plugin's cycle counter.
 *   cycle       guest cycles at the access (after the wait-state charge)
 *   ns          cycle converted to nanoseconds with the description's clock
 *   cost_cycles cycles the plugin charged for this access (data wait states)
 *   hz          clock used for the conversion
 *   data        store value (0 for loads)
 */
typedef struct SilKitTx {
    uint64_t seq;
    uint64_t cycle;
    uint64_t ns;
    uint64_t addr;
    uint64_t data;
    uint64_t cost_cycles;
    uint64_t hz;
    uint32_t version;
    uint32_t flags;
    uint32_t size;
    uint32_t reserved;
} SilKitTx;

/*
 * Response: how the SystemC model handled the transaction.
 *   sc_ns      model time after b_transport (sc_time_stamp)
 *   delay_ns   delay annotated by the model
 *   data       value read back for loads
 */
typedef struct SilKitRx {
    uint64_t seq;
    uint64_t qemu_cycle;
    uint64_t qemu_ns;
    uint64_t sc_ns;
    uint64_t delay_ns;
    uint64_t data;
    uint32_t version;
    uint32_t status;
} SilKitRx;

#ifdef __cplusplus
static_assert(sizeof(SilKitTx) == 72, "SilKitTx wire layout changed");
static_assert(sizeof(SilKitRx) == 56, "SilKitRx wire layout changed");
#else
_Static_assert(sizeof(SilKitTx) == 72, "SilKitTx wire layout changed");
_Static_assert(sizeof(SilKitRx) == 56, "SilKitRx wire layout changed");
#endif

#endif /* SILKIT_WIRE_H */