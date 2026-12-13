/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 *
 * Minimal TLM-2.0 memory used by the demo. It is only a stand-in: the bridge
 * binds to any target socket that implements b_transport.
 */
#ifndef DEMO_MEMORY_HPP
#define DEMO_MEMORY_HPP

#include <systemc>
#include <tlm>
#include <tlm_utils/simple_target_socket.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

class DemoMemory : public sc_core::sc_module {
public:
    tlm_utils::simple_target_socket<DemoMemory, 32> socket;
    uint64_t base = 0;
    sc_core::sc_time latency = sc_core::sc_time(100, sc_core::SC_NS);

    explicit DemoMemory(sc_core::sc_module_name name) : sc_core::sc_module(name)
    {
        socket.register_b_transport(this, &DemoMemory::b_transport);
    }

    void configure(uint64_t base_addr, size_t size)
    {
        base = base_addr;
        memory_.assign(size, 0);
    }

private:
    void b_transport(tlm::tlm_generic_payload &payload, sc_core::sc_time &delay)
    {
        const uint64_t addr = payload.get_address();
        const unsigned len = payload.get_data_length();

        if (addr < base || addr - base + len > memory_.size()) {
            payload.set_response_status(tlm::TLM_ADDRESS_ERROR_RESPONSE);
            return;
        }

        const size_t offset = static_cast<size_t>(addr - base);
        uint8_t *data = payload.get_data_ptr();
        if (payload.is_write()) {
            std::memcpy(&memory_[offset], data, len);
        } else {
            std::memcpy(data, &memory_[offset], len);
        }
        payload.set_response_status(tlm::TLM_OK_RESPONSE);
        delay += latency;
    }

    std::vector<uint8_t> memory_;
};

#endif /* DEMO_MEMORY_HPP */