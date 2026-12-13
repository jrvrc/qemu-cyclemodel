/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * C interface to the optional SIL Kit bridge used by the QEMU plugin. The
 * implementation is C++ (silkit_bridge.cpp); the plugin itself stays C.
 */
#ifndef SILKIT_BRIDGE_H
#define SILKIT_BRIDGE_H

#include "silkit_wire.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SilKitBridge SilKitBridge;

/*
 * Create a participant and join the SIL Kit registry at `uri`.
 * `prefix` is the topic prefix ("<prefix>/tx" and "<prefix>/rx").
 * `log_path` may be NULL; when set, every published record is also written
 * there as one JSON object per line.
 * Returns NULL on failure.
 */
SilKitBridge *silkit_bridge_create(const char *name, const char *uri,
                                   const char *prefix, const char *log_path);

/* Publish one request record. Returns 0 on success. */
int silkit_bridge_publish(SilKitBridge *b, const SilKitTx *tx);

/*
 * Wait until a response for `seq` has been received, or `timeout_ms` expires.
 * Returns 0 when the response arrived, -1 on timeout.
 */
int silkit_bridge_wait(SilKitBridge *b, uint64_t seq, int timeout_ms);

/* Stop the lifecycle and shut the participant down. */
void silkit_bridge_destroy(SilKitBridge *b);

#ifdef __cplusplus
}
#endif

#endif /* SILKIT_BRIDGE_H */