/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 *
 * Demo platform: a SIL Kit <-> SystemC bridge bound to a simple TLM memory.
 * Replace DemoMemory with any module that exposes a TLM target socket.
 */
#include <systemc>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

#include "demo_memory.hpp"
#include "silkit_sc_bridge.hpp"

namespace {

void usage(const char *argv0)
{
    std::fprintf(stderr,
                 "usage: %s [options]\n"
                 "  --participant <name>   SIL Kit participant name (default systemc)\n"
                 "  --uri <uri>            registry URI (default silkit://localhost:8501)\n"
                 "  --topic <prefix>       topic prefix (default cyclemodel)\n"
                 "  --log <file>           JSONL timing log (default silkit_sc.jsonl)\n"
                 "  --base <addr>          model base address (default 0x80100000)\n"
                 "  --size <bytes>         model size (default 4096)\n"
                 "  --latency-ns <ns>      b_transport delay per access (default 100)\n",
                 argv0);
}

} // namespace

int sc_main(int argc, char **argv)
{
    cyclemodel::BridgeConfig config;
    config.log_path = "silkit_sc.jsonl";
    uint64_t base = 0x80100000ull;
    size_t size = 4096;
    uint64_t latency_ns = 100;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        auto next = [&]() -> const char * {
            return (i + 1 < argc) ? argv[++i] : nullptr;
        };
        if (!std::strcmp(arg, "--participant")) {
            if (const char *v = next()) config.participant = v;
        } else if (!std::strcmp(arg, "--uri")) {
            if (const char *v = next()) config.registry_uri = v;
        } else if (!std::strcmp(arg, "--topic")) {
            if (const char *v = next()) config.topic_prefix = v;
        } else if (!std::strcmp(arg, "--log")) {
            if (const char *v = next()) config.log_path = v;
        } else if (!std::strcmp(arg, "--base")) {
            if (const char *v = next()) base = std::strtoull(v, nullptr, 0);
        } else if (!std::strcmp(arg, "--size")) {
            if (const char *v = next()) size = std::strtoull(v, nullptr, 0);
        } else if (!std::strcmp(arg, "--latency-ns")) {
            if (const char *v = next()) latency_ns = std::strtoull(v, nullptr, 0);
        } else {
            usage(argv[0]);
            return 2;
        }
    }

    DemoMemory memory("memory");
    memory.configure(base, size);
    memory.latency = sc_core::sc_time(latency_ns, sc_core::SC_NS);

    try {
        cyclemodel::SilKitScBridge bridge("bridge", config);
        bridge.socket.bind(memory.socket);
        sc_core::sc_start();
    } catch (const std::exception &e) {
        std::fprintf(stderr, "cyclemodel_sc_demo: %s\n", e.what());
        return 1;
    }
    return 0;
}