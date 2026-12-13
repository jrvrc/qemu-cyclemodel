// Copyright (c) 2026 jrvrc
// SPDX-License-Identifier: Apache-2.0
// Verilator harness for Ibex (via ibex_wrap): 1 MiB RAM at 0x80000000,
// per-region wait states, marker store logging, exit on a store to the
// sifive_test address. Output format matches the QEMU cyclemodel plugin
// ("MARK <id> <cycle>").
//
// Memory protocol: a request is granted when no earlier transfer is
// outstanding or that transfer completes in this cycle; the response (rvalid)
// follows 1 + wait-states cycles after the grant. With zero wait states the
// port sustains one transfer per cycle.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "Vibex_wrap.h"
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

uint32_t read_word(uint32_t addr)
{
    uint32_t v = 0;
    if (addr >= RAM_BASE && addr - RAM_BASE < RAM_SIZE) {
        memcpy(&v, &ram[(addr - RAM_BASE) & ~3u], 4);
    }
    return v;
}

// One outstanding transfer on a memory port.
struct Port {
    bool busy = false;
    int remaining = 0;     // cycles until rvalid
    uint32_t rdata = 0;
};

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
    Vibex_wrap *top = new Vibex_wrap;

    top->boot_addr_i = RAM_BASE;  // Ibex starts at boot_addr + 0x80
    top->rst_ni = 0;
    top->instr_gnt_i = top->instr_rvalid_i = 0;
    top->data_gnt_i = top->data_rvalid_i = 0;
    top->instr_rdata_i = top->data_rdata_i = 0;
    for (int i = 0; i < 20; i++) {
        top->clk_i = 0; top->eval();
        top->clk_i = 1; top->eval();
    }
    top->rst_ni = 1;

    Port ip, dp;
    uint64_t cycle = 0;
    bool done = false;

    while (!done && cycle < max_cycles) {
        top->clk_i = 0;
        top->eval();

        // Responses due this cycle.
        bool irv = ip.busy && ip.remaining == 0;
        bool drv = dp.busy && dp.remaining == 0;
        top->instr_rvalid_i = irv;
        top->instr_rdata_i = irv ? ip.rdata : 0;
        top->data_rvalid_i = drv;
        top->data_rdata_i = drv ? dp.rdata : 0;
        top->eval();

        // Grants: free port, or the outstanding transfer completes now.
        bool igrant = top->instr_req_o && (!ip.busy || irv);
        bool dgrant = top->data_req_o && (!dp.busy || drv);
        top->instr_gnt_i = igrant;
        top->data_gnt_i = dgrant;
        top->eval();

        // Advance port state: complete old transfer, start new one.
        if (irv) ip.busy = false;
        if (drv) dp.busy = false;
        if (ip.busy) ip.remaining--;
        if (dp.busy) dp.remaining--;

        if (igrant) {
            uint32_t a = top->instr_addr_o;
            const Region *r = find_region(a);
            ip.busy = true;
            ip.remaining = 1 + (r ? r->fetch_ws : 0) - 1;  // rvalid 1+ws cycles after grant
            ip.rdata = read_word(a);
            if (ip.remaining == 0) { /* rvalid in the next cycle */ }
        }
        if (dgrant) {
            uint32_t a = top->data_addr_o;
            const Region *r = find_region(a);
            dp.busy = true;
            dp.remaining = 1 + (r ? r->data_ws : 0) - 1;
            if (top->data_we_o) {
                uint32_t wdata = top->data_wdata_o, be = top->data_be_o;
                if (a == marker) {
                    printf("MARK %u %llu\n", wdata, (unsigned long long)cycle);
                }
                if (a == EXIT_ADDR) {
                    done = true;
                } else if (a >= RAM_BASE && a - RAM_BASE < RAM_SIZE) {
                    uint32_t o = (a - RAM_BASE) & ~3u;
                    for (int b = 0; b < 4; b++)
                        if (be & (1u << b))
                            ram[o + b] = (wdata >> (8 * b)) & 0xff;
                }
                dp.rdata = 0;
            } else {
                dp.rdata = read_word(a);
            }
        }

        top->clk_i = 1;
        top->eval();
        cycle++;
    }

    printf("CYCLES total=%llu\n", (unsigned long long)cycle);
    delete top;
    return done ? 0 : 5;
}
