/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 *
 * SystemC participant that receives QEMU bus transactions over SIL Kit and
 * forwards them to any TLM-2.0 target through a simple_initiator_socket.
 */
#ifndef SILKIT_SC_BRIDGE_HPP
#define SILKIT_SC_BRIDGE_HPP

#include <systemc>
#include <tlm>
#include <tlm_utils/simple_initiator_socket.h>

#include <memory>
#include <string>

#include "silkit_wire.h"

namespace cyclemodel {

struct BridgeConfig {
    std::string participant = "systemc";
    std::string registry_uri = "silkit://localhost:8501";
    std::string topic_prefix = "cyclemodel";
    std::string log_path;
};

/*
 * Bind `socket` to the model's target socket. The bridge is an initiator, so
 * any TLM-2.0 target (b_transport) can be attached without changes:
 *
 *   DemoMemory mem("mem");
 *   SilKitScBridge bridge("bridge", cfg);
 *   bridge.socket.bind(mem.socket);
 */
class SilKitScBridge : public sc_core::sc_module {
public:
    tlm_utils::simple_initiator_socket<SilKitScBridge, 32> socket;

    #if SC_VERSION_MAJOR < 3
    SC_HAS_PROCESS(SilKitScBridge);
#endif
    SilKitScBridge(sc_core::sc_module_name name, const BridgeConfig &config);
    ~SilKitScBridge() override;

private:
    void run();
    void keepalive();
    void handle(const SilKitTx &tx);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cyclemodel

#endif /* SILKIT_SC_BRIDGE_HPP */