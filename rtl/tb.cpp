// Copyright (c) 2026 jrvrc
// SPDX-License-Identifier: Apache-2.0
// Verilator harness for PicoRV32: 1 MiB RAM at 0x80000000, per-region wait
// states, marker store logging, exit on a store to the sifive_test address.
// Output format matches the QEMU cyclemodel plugin ("MARK <id> <cycle>").
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "Vpicorv32.h"
#include "verilated.h"

namespace {

constexpr uint32_t RAM_BASE = 0x80000000u;
constexpr uint32_t RAM_SIZE = 0x100000u;
constexpr uint32_t EXIT_ADDR = 0x00100000u;

struct Region {
    uint32_t base, size, fetch_ws, data_ws;
};

std::vector<Region> regions;
std::vector<uint8_t> ram(RAM_SIZE, 0);

const Region *find_region(uint32_t a)
{
    for (const auto &r : regions)
        if (a >= r.base && a - r.base < r.size)
            return &r;
    return nullptr;
}

}  // namespace

int main(int argc, char **argv)
{
    const char *bin = nullptr;
    uint32_t marker = 0xffffffffu;
    uint64_t max_cycles = 200000000ull;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--marker") && i + 1 < argc) {
            marker = strtoul(argv[++i], nullptr, 0);
        } else if (!strcmp(argv[i], "--max-cycles") && i + 1 < argc) {
            max_cycles = strtoull(argv[++i], nullptr, 0);
        } else if (!strcmp(argv[i], "--wait") && i + 1 < argc) {
            Region r{};
            if (sscanf(argv[++i], "%i:%i:%u:%u", (int *)&r.base, (int *)&r.size,
                       &r.fetch_ws, &r.data_ws) != 4) {
                fprintf(stderr, "bad --wait\n");
                return 2;
            }
            regions.push_back(r);
        } else if (argv[i][0] != '-') {
            bin = argv[i];
        }
    }
    if (!bin) {
        fprintf(stderr, "usage: %s [--marker A] [--wait base:size:fetch:data]... fw.bin\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(bin, "rb");
    if (!f || fread(ram.data(), 1, RAM_SIZE, f) == 0) {
        fprintf(stderr, "cannot read %s\n", bin);
        return 2;
    }
    fclose(f);

    Verilated::commandArgs(argc, argv);
    Vpicorv32 *top = new Vpicorv32;

    top->clk = 0;
    top->resetn = 0;
    top->irq = 0;
    top->mem_ready = 0;
    top->mem_rdata = 0;
    for (int i = 0; i < 10; i++) {
        top->clk = 0; top->eval();
        top->clk = 1; top->eval();
    }
    top->resetn = 1;

    uint64_t cycle = 0;
    uint32_t wait_cnt = 0;
    bool done = false;

    while (!done && cycle < max_cycles) {
        top->clk = 0;
        top->eval();

        // Combinational response to the request visible in this cycle.
        bool valid = top->mem_valid;
        uint32_t addr = top->mem_addr;
        bool instr = top->mem_instr;
        const Region *r = valid ? find_region(addr) : nullptr;
        uint32_t ws = r ? (instr ? r->fetch_ws : r->data_ws) : 0;
        bool ready = valid && wait_cnt >= ws;

        top->mem_ready = ready;
        top->mem_rdata = 0;
        if (ready && !top->mem_wstrb) {
            if (addr >= RAM_BASE && addr - RAM_BASE < RAM_SIZE) {
                uint32_t o = (addr - RAM_BASE) & ~3u;
                memcpy((void *)&top->mem_rdata, &ram[o], 4);
            } else {
                fprintf(stderr, "read outside RAM: 0x%08x\n", addr);
                return 3;
            }
        }
        top->eval();

        if (ready) {
            uint32_t wstrb = top->mem_wstrb;
            if (wstrb) {
                uint32_t wdata = top->mem_wdata;
                if (addr == marker) {
                    printf("MARK %u %llu\n", wdata, (unsigned long long)cycle);
                }
                if (addr == EXIT_ADDR) {
                    done = true;
                } else if (addr >= RAM_BASE && addr - RAM_BASE < RAM_SIZE) {
                    uint32_t o = (addr - RAM_BASE) & ~3u;
                    for (int b = 0; b < 4; b++)
                        if (wstrb & (1u << b))
                            ram[o + b] = (wdata >> (8 * b)) & 0xff;
                } else {
                    fprintf(stderr, "write outside RAM: 0x%08x\n", addr);
                    return 3;
                }
            }
            wait_cnt = 0;
        } else if (valid) {
            wait_cnt++;
        }

        top->clk = 1;
        top->eval();
        cycle++;
        if (top->trap) {
            fprintf(stderr, "trap at cycle %llu\n", (unsigned long long)cycle);
            return 4;
        }
    }

    printf("CYCLES total=%llu\n", (unsigned long long)cycle);
    delete top;
    return done ? 0 : 5;
}
